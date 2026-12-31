/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/disk/mmc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_disk_mmc, CONFIG_DRIVER_DISK_LOG_LEVEL);

#define SECTOR_SIZE 512U

#define SD_GO_IDLE_STATE        0U
#define SD_ALL_SEND_CID         2U
#define SD_SEND_RELATIVE_ADDR   3U
#define SD_SWITCH_FUNC          6U
#define SD_SELECT_CARD          7U
#define SD_SEND_IF_COND         8U
#define SD_SEND_CSD             9U
#define SD_SEND_CID             10U
#define SD_STOP_TRANSMISSION    12U
#define SD_SEND_STATUS          13U
#define SD_SET_BLOCKLEN         16U
#define SD_READ_SINGLE_BLOCK    17U
#define SD_READ_MULTIPLE_BLOCK  18U
#define SD_WRITE_BLOCK          24U
#define SD_WRITE_MULTIPLE_BLOCK 25U
#define SD_APP_CMD              55U
#define SD_SPI_READ_OCR         58U
#define SD_SPI_CRC_ON_OFF       59U
#define SD_APP_SET_BUS_WIDTH    6U
#define SD_APP_SEND_OP_COND     41U

// 2.7-3.6 V, and the check pattern
#define IF_COND_ARG     0x1aaU
#define IF_COND_MASK    0xfffU
#define OCR_VOLTAGES    0x00ff8000U
#define OCR_HCS         PBL_BIT(30)
#define OCR_BUSY        PBL_BIT(31)
#define BUS_WIDTH_4_ARG 2U

#define SWITCH_CHECK_HS   0x00fffff1U
#define SWITCH_SET_HS     0x80fffff1U
#define SWITCH_STATUS_LEN 64U
// Function group 1: support bits 415:400, selected function bits 379:376
#define SWITCH_HS_SUPPORT_BYTE 13U
#define SWITCH_HS_SUPPORT_BIT  PBL_BIT(1)
#define SWITCH_HS_RESULT_BYTE  16U
#define SWITCH_HS_RESULT_MASK  PBL_GENMASK(3, 0)

#define R1_ERRORS         0xfdf90008U
#define R1_OUT_OF_RANGE   PBL_BIT(31)
#define R1_READY_FOR_DATA PBL_BIT(8)
#define R1_STATE_MASK     PBL_GENMASK(12, 9)
#define R1_STATE_IDLE     0U
#define R1_STATE_TRAN     4U

#define REG_LEN 16U

#define CSD_CCC_SWITCH PBL_BIT(10)

// Identification clocks, tried in turn
static const uint32_t s_init_hz[] = {400000U, 300000U, 200000U, 100000U};

#define CLOCK_DS_HZ 25000000U
#define CLOCK_HS_HZ 50000000U

// Power ramp, then the 74 clocks before the first command
#define POWER_UP_MS        10U
#define GO_IDLE_MS         1U
#define OP_COND_TIMEOUT_MS 1000U
#define OP_COND_POLL_MS    10U
// Well past the specified 500 ms, which cards exceed after long writes
#define BUSY_TIMEOUT_MS  10000U
#define BUSY_POLL_MIN_US 32U
#define BUSY_POLL_MAX_US 32000U
// Looking for a card on a host that cannot tell whether it has one
#define POLL_PERIOD PBL_SEC(1U)
// From the last transfer to powering the card off, on a host that may
#define IDLE_DELAY PBL_SEC(3U)

static const struct pbl_disk_mmc *prv_mmc(const struct pbl_disk *disk) {
  return PBL_CONTAINER_OF(disk, const struct pbl_disk_mmc, disk);
}

// Bits of a 136-bit response, numbered from its bit 0 in resp[3]
static uint32_t prv_resp_bits(const uint32_t resp[4], uint32_t start, uint32_t size) {
  const uint32_t mask = (size < 32U) ? (PBL_BIT(size) - 1U) : UINT32_MAX;
  const uint32_t word = 3U - start / 32U;
  const uint32_t shift = start % 32U;
  uint32_t value = resp[word] >> shift;

  if (size + shift > 32U) {
    value |= resp[word - 1U] << (32U - shift);
  }

  return value & mask;
}

static int prv_cmd(const struct pbl_disk_mmc *mmc, uint8_t opcode, uint32_t arg, uint32_t flags,
                   uint32_t *resp) {
  struct pbl_mmc_cmd cmd = {
    .opcode = opcode,
    .arg = arg,
    .flags = flags,
  };
  int ret;

  ret = pbl_mmc_request(mmc->host, &cmd, nullptr);
  if (ret != 0) {
    return ret;
  }

  if (resp != nullptr) {
    *resp = cmd.resp[0];
  }

  return 0;
}

static int prv_cmd_r1(const struct pbl_disk_mmc *mmc, uint8_t opcode, uint32_t arg, uint32_t flags,
                      uint32_t errors, uint32_t *resp) {
  uint32_t status;
  int ret;

  ret = prv_cmd(mmc, opcode, arg, flags, &status);
  if (ret != 0) {
    return ret;
  }

  if ((status & errors) != 0U) {
    PBL_LOG_DBG("CMD%u status 0x%08" PRIx32, opcode, status);
    return -EIO;
  }

  if (resp != nullptr) {
    *resp = status;
  }

  return 0;
}

static int prv_app_cmd(const struct pbl_disk_mmc *mmc, uint8_t opcode, uint32_t arg, uint32_t flags,
                       uint32_t *resp) {
  int ret;

  ret = prv_cmd_r1(mmc, SD_APP_CMD, (uint32_t)mmc->state->rca << 16, PBL_MMC_RSP_R1, R1_ERRORS,
                   nullptr);
  if (ret != 0) {
    return ret;
  }

  if ((flags & PBL_MMC_RSP_OPCODE) != 0U) {
    return prv_cmd_r1(mmc, opcode, arg, flags, R1_ERRORS, resp);
  }

  return prv_cmd(mmc, opcode, arg, flags, resp);
}

static int prv_wait_ready(const struct pbl_disk_mmc *mmc, uint32_t errors) {
  const uint64_t start = pbl_uptime_ms();
  uint32_t delay_us = BUSY_POLL_MIN_US;
  uint32_t status;
  int ret;

  while (true) {
    const bool expired = pbl_uptime_ms() - start > BUSY_TIMEOUT_MS;

    ret = prv_cmd_r1(mmc, SD_SEND_STATUS, (uint32_t)mmc->state->rca << 16, PBL_MMC_RSP_R1, errors,
                     &status);
    if (ret != 0) {
      return ret;
    }

    if ((status & R1_READY_FOR_DATA) != 0U &&
        PBL_FIELD_GET(R1_STATE_MASK, status) == R1_STATE_TRAN) {
      return 0;
    }

    if (expired) {
      return -ETIMEDOUT;
    }

    // Poll less and less often, to leave the CPU to others while the card programs
    if (delay_us < 1000U) {
      pbl_busy_wait_us(delay_us);
    } else {
      pbl_sleep_ms(delay_us / 1000U);
    }
    if (delay_us < BUSY_POLL_MAX_US) {
      delay_us *= 2U;
    }
  }
}

static int prv_set_ios(const struct pbl_disk_mmc *mmc, uint32_t clock_hz, uint8_t bus_width) {
  struct pbl_mmc_caps caps;
  struct pbl_mmc_ios ios;

  pbl_mmc_get_caps(mmc->host, &caps);
  ios = (struct pbl_mmc_ios){
    .clock_hz = PBL_MIN(clock_hz, caps.max_hz),
    .bus_width = bus_width,
    .power = true,
  };

  return pbl_mmc_set_ios(mmc->host, &ios);
}

static int prv_switch_func(const struct pbl_disk_mmc *mmc, uint32_t arg) {
  struct pbl_mmc_cmd cmd = {
    .opcode = SD_SWITCH_FUNC,
    .arg = arg,
    .flags = PBL_MMC_RSP_R1,
  };
  const struct pbl_mmc_data data = {
    .buf = mmc->state->switch_status,
    .blksz = SWITCH_STATUS_LEN,
    .blocks = 1U,
  };

  return pbl_mmc_request(mmc->host, &cmd, &data);
}

// The SD high-speed timing, if the card has it. Returns the clock the card then takes.
static uint32_t prv_high_speed(const struct pbl_disk_mmc *mmc, const uint32_t csd[4]) {
  const uint8_t *status = mmc->state->switch_status;
  struct pbl_mmc_caps caps;

  pbl_mmc_get_caps(mmc->host, &caps);
  if ((caps.flags & PBL_MMC_CAP_SD_HIGHSPEED) == 0U ||
      (prv_resp_bits(csd, 84U, 12U) & CSD_CCC_SWITCH) == 0U) {
    return CLOCK_DS_HZ;
  }

  if (prv_switch_func(mmc, SWITCH_CHECK_HS) != 0 ||
      (status[SWITCH_HS_SUPPORT_BYTE] & SWITCH_HS_SUPPORT_BIT) == 0U) {
    return CLOCK_DS_HZ;
  }

  if (prv_switch_func(mmc, SWITCH_SET_HS) != 0 ||
      (status[SWITCH_HS_RESULT_BYTE] & SWITCH_HS_RESULT_MASK) != 1U) {
    return CLOCK_DS_HZ;
  }

  return CLOCK_HS_HZ;
}

static uint32_t prv_csd_sectors(const uint32_t csd[4]) {
  uint32_t c_size;

  if (prv_resp_bits(csd, 126U, 2U) == 0U) {
    uint32_t read_bl_len = prv_resp_bits(csd, 80U, 4U);
    uint32_t c_size_mult = prv_resp_bits(csd, 47U, 3U);

    c_size = prv_resp_bits(csd, 62U, 12U);
    return (uint32_t)(((uint64_t)(c_size + 1U) << (c_size_mult + 2U + read_bl_len)) / SECTOR_SIZE);
  }

  c_size = prv_resp_bits(csd, 48U, 22U);
  return (c_size + 1U) * 1024U;
}

// Wait for the card to leave its power-up, telling the host's voltages and capacity support
static int prv_op_cond(const struct pbl_disk_mmc *mmc, bool v2) {
  const uint64_t start = pbl_uptime_ms();
  uint32_t ocr;
  int ret;

  while (true) {
    const bool expired = pbl_uptime_ms() - start > OP_COND_TIMEOUT_MS;

    ret = prv_app_cmd(mmc, SD_APP_SEND_OP_COND, OCR_VOLTAGES | (v2 ? OCR_HCS : 0U), PBL_MMC_RSP_R3,
                      &ocr);
    if (ret != 0) {
      return ret;
    }

    if ((ocr & OCR_BUSY) != 0U) {
      mmc->state->high_capacity = (ocr & OCR_HCS) != 0U;
      return 0;
    }

    if (expired) {
      return -ETIMEDOUT;
    }

    pbl_sleep_ms(OP_COND_POLL_MS);
  }
}

static bool prv_is_spi(const struct pbl_disk_mmc *mmc) {
  struct pbl_mmc_caps caps;

  pbl_mmc_get_caps(mmc->host, &caps);

  return (caps.flags & PBL_MMC_CAP_SPI) != 0U;
}

// In the SPI mode the card tells its power-up in its status, its OCR with a command of its own and
// its CSD as a block, has no address and is always selected
// An SPI card sends its 16-byte registers as data
static int prv_read_reg_spi(const struct pbl_disk_mmc *mmc, uint8_t opcode, uint32_t reg[4]) {
  uint8_t *buf = mmc->state->switch_status;
  struct pbl_mmc_cmd cmd = {.opcode = opcode, .flags = PBL_MMC_RSP_R1};
  const struct pbl_mmc_data data = {.buf = buf, .blksz = REG_LEN, .blocks = 1U};
  int ret;

  ret = pbl_mmc_request(mmc->host, &cmd, &data);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < 4U; i++) {
    reg[i] = pbl_get_be32(&buf[i * 4U]);
  }

  return 0;
}

static int prv_identify_spi(const struct pbl_disk_mmc *mmc, bool v2, uint32_t csd[4]) {
  struct pbl_disk_mmc_state *state = mmc->state;
  const uint64_t start = pbl_uptime_ms();
  uint32_t resp;
  int ret;

  ret = prv_cmd_r1(mmc, SD_SPI_CRC_ON_OFF, 1U, PBL_MMC_RSP_R1, R1_ERRORS, nullptr);
  if (ret != 0) {
    return ret;
  }

  while (true) {
    const bool expired = pbl_uptime_ms() - start > OP_COND_TIMEOUT_MS;

    ret = prv_app_cmd(mmc, SD_APP_SEND_OP_COND, v2 ? OCR_HCS : 0U, PBL_MMC_RSP_R1, &resp);
    if (ret != 0) {
      return ret;
    }

    if (PBL_FIELD_GET(R1_STATE_MASK, resp) != R1_STATE_IDLE) {
      break;
    }

    if (expired) {
      return -ETIMEDOUT;
    }

    pbl_sleep_ms(OP_COND_POLL_MS);
  }

  ret = prv_cmd(mmc, SD_SPI_READ_OCR, 0U, PBL_MMC_RSP_R3, &resp);
  if (ret != 0) {
    return ret;
  }
  state->high_capacity = (resp & OCR_HCS) != 0U;

  ret = prv_read_reg_spi(mmc, SD_SEND_CID, state->cid);
  if (ret != 0) {
    return ret;
  }

  return prv_read_reg_spi(mmc, SD_SEND_CSD, csd);
}

static int prv_identify_native(const struct pbl_disk_mmc *mmc, bool v2, uint32_t csd[4]) {
  struct pbl_disk_mmc_state *state = mmc->state;
  struct pbl_mmc_cmd cmd;
  uint32_t resp;
  int ret;

  ret = prv_op_cond(mmc, v2);
  if (ret != 0) {
    return ret;
  }

  cmd = (struct pbl_mmc_cmd){.opcode = SD_ALL_SEND_CID, .flags = PBL_MMC_RSP_R2};
  ret = pbl_mmc_request(mmc->host, &cmd, nullptr);
  if (ret != 0) {
    return ret;
  }
  memcpy(state->cid, cmd.resp, sizeof(state->cid));

  ret = prv_cmd(mmc, SD_SEND_RELATIVE_ADDR, 0U, PBL_MMC_RSP_R6, &resp);
  if (ret != 0) {
    return ret;
  }
  state->rca = (uint16_t)(resp >> 16);

  cmd = (struct pbl_mmc_cmd){
    .opcode = SD_SEND_CSD,
    .arg = (uint32_t)state->rca << 16,
    .flags = PBL_MMC_RSP_R2,
  };
  ret = pbl_mmc_request(mmc->host, &cmd, nullptr);
  if (ret != 0) {
    return ret;
  }
  memcpy(csd, cmd.resp, sizeof(cmd.resp));

  return prv_cmd_r1(mmc, SD_SELECT_CARD, (uint32_t)state->rca << 16, PBL_MMC_RSP_R1B, R1_ERRORS,
                    nullptr);
}

static int prv_identify(const struct pbl_disk_mmc *mmc, uint32_t init_hz) {
  struct pbl_disk_mmc_state *state = mmc->state;
  struct pbl_mmc_caps caps;
  uint32_t csd[4];
  uint32_t resp;
  bool v2;
  int ret;

  pbl_mmc_get_caps(mmc->host, &caps);

  ret = prv_set_ios(mmc, 0U, 1U);
  if (ret != 0) {
    return ret;
  }
  pbl_sleep_ms(POWER_UP_MS);

  ret = prv_set_ios(mmc, init_hz, 1U);
  if (ret != 0) {
    return ret;
  }
  pbl_sleep_ms(POWER_UP_MS);

  state->rca = 0U;
  ret = prv_cmd(mmc, SD_GO_IDLE_STATE, 0U, PBL_MMC_RSP_NONE, nullptr);
  if (ret != 0) {
    return ret;
  }
  pbl_sleep_ms(GO_IDLE_MS);

  ret = prv_cmd(mmc, SD_SEND_IF_COND, IF_COND_ARG, PBL_MMC_RSP_R7, &resp);
  if (ret == 0 && (resp & IF_COND_MASK) != IF_COND_ARG) {
    return -EIO;
  }
  if (ret != 0 && ret != -ETIMEDOUT) {
    return ret;
  }
  v2 = (ret == 0);

  ret = prv_is_spi(mmc) ? prv_identify_spi(mmc, v2, csd) : prv_identify_native(mmc, v2, csd);
  if (ret != 0) {
    return ret;
  }
  state->sector_count = prv_csd_sectors(csd);

  ret = prv_wait_ready(mmc, R1_ERRORS);
  if (ret != 0) {
    return ret;
  }

  if (!state->high_capacity) {
    ret = prv_cmd_r1(mmc, SD_SET_BLOCKLEN, SECTOR_SIZE, PBL_MMC_RSP_R1, R1_ERRORS, nullptr);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_set_ios(mmc, CLOCK_DS_HZ, 1U);
  if (ret != 0) {
    return ret;
  }

  if (caps.bus_width >= 4U) {
    ret = prv_app_cmd(mmc, SD_APP_SET_BUS_WIDTH, BUS_WIDTH_4_ARG, PBL_MMC_RSP_R1, nullptr);
    if (ret != 0) {
      return ret;
    }

    ret = prv_set_ios(mmc, CLOCK_DS_HZ, 4U);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_set_ios(mmc, prv_high_speed(mmc, csd), PBL_MIN(caps.bus_width, 4U));
  if (ret != 0) {
    return ret;
  }

  PBL_LOG_DBG("%s: SD%s card, %" PRIu32 " sectors", mmc->disk.dev.name,
              state->high_capacity ? "HC/XC" : "SC", state->sector_count);

  return 0;
}

static void prv_power_off(const struct pbl_disk_mmc *mmc) {
  (void)pbl_mmc_set_ios(mmc->host, &(const struct pbl_mmc_ios){.bus_width = 1U});
}

static void prv_idle_restart(const struct pbl_disk_mmc *mmc) {
  struct pbl_mmc_caps caps;

  pbl_mmc_get_caps(mmc->host, &caps);
  if ((caps.flags & (PBL_MMC_CAP_POWER_OFF_CARD | PBL_MMC_CAP_NEEDS_POLL)) ==
      PBL_MMC_CAP_POWER_OFF_CARD) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &mmc->state->idle, IDLE_DELAY);
  }
}

static void prv_idle(struct pbl_work *work) {
  struct pbl_delayed_work *dwork = PBL_CONTAINER_OF(work, struct pbl_delayed_work, work);
  struct pbl_disk_mmc_state *state = PBL_CONTAINER_OF(dwork, struct pbl_disk_mmc_state, idle);
  const struct pbl_disk_mmc *mmc = state->mmc;

  if (pbl_mmc_claim(mmc->host) != 0) {
    return;
  }

  // Not if a transfer came in while this waited for the host
  if (state->present && !state->off && !pbl_delayed_work_is_pending(dwork)) {
    prv_power_off(mmc);
    state->off = true;
    // Look for the card going, for want of an interrupt
    if (pbl_mmc_set_cd_saving(mmc->host, true) == 0) {
      (void)pbl_delayed_work_schedule(&pbl_sys_workq, &state->rescan, POLL_PERIOD);
    }
  }

  pbl_mmc_release(mmc->host);
}

static int prv_wake(const struct pbl_disk_mmc *mmc) {
  struct pbl_disk_mmc_state *state = mmc->state;
  uint32_t cid[4];
  int ret;

  if (!state->off) {
    return 0;
  }

  state->off = false;
  (void)pbl_mmc_set_cd_saving(mmc->host, false);

  memcpy(cid, state->cid, sizeof(cid));
  ret = prv_identify(mmc, state->init_hz);
  if (ret != 0) {
    return ret;
  }

  // Another card: the rescan after a failed transfer takes it as a new medium
  if (memcmp(cid, state->cid, sizeof(cid)) != 0) {
    state->present = false;
    return -ENXIO;
  }

  return 0;
}

// Check that the card still answers, and look for one otherwise: a card that stopped answering
// may be another one. Returns whether the medium changed.
static bool prv_rescan_locked(const struct pbl_disk_mmc *mmc, int *err) {
  struct pbl_disk_mmc_state *state = mmc->state;
  const int cd = pbl_mmc_get_cd(mmc->host);
  bool changed = false;

  *err = 0;

  if (state->present) {
    // The next transfer finds out whether a card that is off is still the same one
    if (cd != 0 && state->off) {
      if (pbl_mmc_set_cd_saving(mmc->host, true) == 0) {
        (void)pbl_delayed_work_schedule(&pbl_sys_workq, &state->rescan, POLL_PERIOD);
      }
      return false;
    }

    if (cd != 0 && prv_cmd_r1(mmc, SD_SEND_STATUS, (uint32_t)state->rca << 16, PBL_MMC_RSP_R1, 0U,
                              nullptr) == 0) {
      return false;
    }

    PBL_LOG_DBG("%s: card removed", mmc->disk.dev.name);
    state->present = false;
    state->off = false;
    (void)pbl_mmc_set_cd_saving(mmc->host, false);
    changed = true;
  }

  if (cd != 0) {
    for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(s_init_hz); i++) {
      *err = prv_identify(mmc, s_init_hz[i]);
      if (*err == 0) {
        state->present = true;
        state->init_hz = s_init_hz[i];
        prv_idle_restart(mmc);
        return true;
      }
    }
  }

  prv_power_off(mmc);

  return changed;
}

static void prv_rescan(struct pbl_work *work) {
  struct pbl_delayed_work *dwork = PBL_CONTAINER_OF(work, struct pbl_delayed_work, work);
  struct pbl_disk_mmc_state *state = PBL_CONTAINER_OF(dwork, struct pbl_disk_mmc_state, rescan);
  const struct pbl_disk_mmc *mmc = state->mmc;
  struct pbl_mmc_caps caps;
  bool changed;
  bool present;
  int err;

  if (pbl_mmc_claim(mmc->host) != 0) {
    return;
  }

  changed = prv_rescan_locked(mmc, &err);
  present = state->present;
  pbl_mmc_release(mmc->host);

  pbl_mmc_get_caps(mmc->host, &caps);
  if ((caps.flags & PBL_MMC_CAP_NEEDS_POLL) != 0U) {
    (void)pbl_delayed_work_schedule(&pbl_sys_workq, &state->rescan, POLL_PERIOD);
  }

  if (changed) {
    pbl_disk_report_media(&mmc->disk, present);
  }
}

static void prv_card_detect_changed(const struct pbl_mmc_host *host,
                                    struct pbl_mmc_listener *listener) {
  struct pbl_disk_mmc_state *state =
      PBL_CONTAINER_OF(listener, struct pbl_disk_mmc_state, listener);

  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->rescan, PBL_NO_WAIT);
}

static int prv_init(const struct pbl_disk *disk) {
  const struct pbl_disk_mmc *mmc = prv_mmc(disk);
  struct pbl_disk_mmc_state *state = mmc->state;
  struct pbl_mmc_caps caps;
  int err;
  int ret;

  state->mmc = mmc;
  state->present = false;
  state->listener.card_detect_changed = prv_card_detect_changed;
  state->off = false;
  pbl_delayed_work_init(&state->rescan, prv_rescan);
  pbl_delayed_work_init(&state->idle, prv_idle);

  ret = pbl_mmc_claim(mmc->host);
  if (ret != 0) {
    return ret;
  }

  (void)prv_rescan_locked(mmc, &err);
  pbl_mmc_release(mmc->host);

  pbl_mmc_get_caps(mmc->host, &caps);
  if ((caps.flags & PBL_MMC_CAP_NONREMOVABLE) != 0U) {
    return state->present ? 0 : ((err != 0) ? err : -ENODEV);
  }

  pbl_mmc_add_listener(mmc->host, &state->listener);
  if ((caps.flags & PBL_MMC_CAP_NEEDS_POLL) != 0U) {
    (void)pbl_delayed_work_schedule(&pbl_sys_workq, &state->rescan, POLL_PERIOD);
  }

  return 0;
}

static int prv_get_info(const struct pbl_disk *disk, struct pbl_disk_info *info) {
  const struct pbl_disk_mmc *mmc = prv_mmc(disk);
  int ret;

  ret = pbl_mmc_claim(mmc->host);
  if (ret != 0) {
    return ret;
  }

  if (mmc->state->present) {
    *info = (struct pbl_disk_info){
      .sector_size = SECTOR_SIZE,
      .sector_count = mmc->state->sector_count,
    };
  } else {
    ret = -ENXIO;
  }

  pbl_mmc_release(mmc->host);

  return ret;
}

static int prv_transfer_locked(const struct pbl_disk_mmc *mmc, uint32_t sector, uint32_t count,
                               void *buf, bool write) {
  struct pbl_mmc_caps caps;
  int ret;

  pbl_mmc_get_caps(mmc->host, &caps);

  while (count > 0U) {
    const uintptr_t misalign = (uintptr_t)buf % PBL_MMC_DATA_ALIGN;
    // An unaligned read goes to the aligned part of the buffer, but for its last sector
    const bool shift = misalign != 0U && !write && count > 1U;
    const bool bounce = misalign != 0U && !shift;
    uint32_t blocks = PBL_MIN(count, caps.max_blocks);
    void *xfer = buf;

    if (shift) {
      blocks = PBL_MIN(count - 1U, caps.max_blocks);
      xfer = (uint8_t *)buf + (PBL_MMC_DATA_ALIGN - misalign);
    } else if (bounce) {
      blocks = PBL_MIN(blocks, (uint32_t)CONFIG_DISK_MMC_BOUNCE_SECTORS);
      xfer = mmc->state->bounce;
    }

    // Cards may flag reads of the last block out of range
    const uint32_t errors = (!write && sector + blocks == mmc->state->sector_count)
                                ? (R1_ERRORS & ~R1_OUT_OF_RANGE)
                                : R1_ERRORS;
    struct pbl_mmc_cmd cmd = {
      .arg = mmc->state->high_capacity ? sector : sector * SECTOR_SIZE,
      .flags = PBL_MMC_RSP_R1,
    };
    const struct pbl_mmc_data data = {
      .buf = xfer,
      .blksz = SECTOR_SIZE,
      .blocks = blocks,
      .write = write,
    };
    int stop_ret = 0;

    if (write) {
      if (bounce) {
        memcpy(xfer, buf, blocks * SECTOR_SIZE);
      }
      cmd.opcode = (blocks > 1U) ? SD_WRITE_MULTIPLE_BLOCK : SD_WRITE_BLOCK;
    } else {
      cmd.opcode = (blocks > 1U) ? SD_READ_MULTIPLE_BLOCK : SD_READ_SINGLE_BLOCK;
    }

    ret = pbl_mmc_request(mmc->host, &cmd, &data);
    // An SPI host ends the writes itself
    if (blocks > 1U && !(write && prv_is_spi(mmc))) {
      stop_ret = prv_cmd_r1(mmc, SD_STOP_TRANSMISSION, 0U, PBL_MMC_RSP_R1B, errors, nullptr);
    }
    if (ret == 0) {
      ret = stop_ret;
    }
    if (ret == 0) {
      ret = prv_wait_ready(mmc, errors);
    }
    if (ret != 0) {
      PBL_LOG_WRN("%s: %s of %" PRIu32 " sectors at %" PRIu32 " failed (%d)", mmc->disk.dev.name,
                  write ? "write" : "read", blocks, sector, ret);
      return ret;
    }

    if (xfer != buf && !write) {
      memmove(buf, xfer, blocks * SECTOR_SIZE);
    }

    sector += blocks;
    count -= blocks;
    buf = (uint8_t *)buf + blocks * SECTOR_SIZE;
  }

  return 0;
}

static int prv_transfer(const struct pbl_disk *disk, uint32_t sector, uint32_t count, void *buf,
                        bool write) {
  const struct pbl_disk_mmc *mmc = prv_mmc(disk);
  struct pbl_mmc_caps caps;
  int ret;

  ret = pbl_mmc_claim(mmc->host);
  if (ret != 0) {
    return ret;
  }

  if (!mmc->state->present) {
    pbl_mmc_release(mmc->host);
    return -ENXIO;
  }

  ret = prv_wake(mmc);
  if (ret == 0) {
    ret = prv_transfer_locked(mmc, sector, count, buf, write);
  }
  prv_idle_restart(mmc);
  pbl_mmc_release(mmc->host);

  // The card may be gone
  pbl_mmc_get_caps(mmc->host, &caps);
  if (ret != 0 && (caps.flags & PBL_MMC_CAP_NONREMOVABLE) == 0U) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &mmc->state->rescan, PBL_NO_WAIT);
  }

  return ret;
}

static int prv_read(const struct pbl_disk *disk, uint32_t sector, uint32_t count, void *buf) {
  return prv_transfer(disk, sector, count, buf, false);
}

static int prv_write(const struct pbl_disk *disk, uint32_t sector, uint32_t count,
                     const void *buf) {
  return prv_transfer(disk, sector, count, (void *)buf, true);
}

const struct pbl_disk_ops pbl_disk_mmc_ops = {
  .init = prv_init,
  .get_info = prv_get_info,
  .read = prv_read,
  .write = prv_write,
};

#include PBL_DT_INSTANCES(sifli_sf32lb57_sdmmc_disk)
