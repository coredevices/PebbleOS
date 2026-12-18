/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/disk/mmc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_disk_mmc, CONFIG_DRIVER_DISK_LOG_LEVEL);

#define SECTOR_SIZE 512U

#define SD_GO_IDLE_STATE        0U
#define SD_ALL_SEND_CID         2U
#define SD_SEND_RELATIVE_ADDR   3U
#define SD_SWITCH_FUNC          6U
#define SD_SELECT_CARD          7U
#define SD_SEND_IF_COND         8U
#define SD_SEND_CSD             9U
#define SD_STOP_TRANSMISSION    12U
#define SD_SEND_STATUS          13U
#define SD_SET_BLOCKLEN         16U
#define SD_READ_SINGLE_BLOCK    17U
#define SD_READ_MULTIPLE_BLOCK  18U
#define SD_WRITE_BLOCK          24U
#define SD_WRITE_MULTIPLE_BLOCK 25U
#define SD_APP_CMD              55U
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
#define R1_STATE_TRAN     4U

#define CSD_CCC_SWITCH PBL_BIT(10)

#define CLOCK_INIT_HZ 400000U
#define CLOCK_DS_HZ   25000000U
#define CLOCK_HS_HZ   50000000U

// Power ramp and the 74 clocks before the first command
#define POWER_UP_MS        2U
#define OP_COND_TIMEOUT_MS 1000U
#define OP_COND_POLL_MS    10U
// Longest an SDXC card takes to program a block
#define BUSY_TIMEOUT_MS 1000U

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
  uint32_t status;
  int ret;

  while (true) {
    ret = prv_cmd_r1(mmc, SD_SEND_STATUS, (uint32_t)mmc->state->rca << 16, PBL_MMC_RSP_R1, errors,
                     &status);
    if (ret != 0) {
      return ret;
    }

    if ((status & R1_READY_FOR_DATA) != 0U &&
        PBL_FIELD_GET(R1_STATE_MASK, status) == R1_STATE_TRAN) {
      return 0;
    }

    if (pbl_uptime_ms() - start > BUSY_TIMEOUT_MS) {
      return -ETIMEDOUT;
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
  const uint8_t *status = (const uint8_t *)mmc->state->switch_status;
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
    return ((c_size + 1U) << (c_size_mult + 2U + read_bl_len)) / SECTOR_SIZE;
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
    ret = prv_app_cmd(mmc, SD_APP_SEND_OP_COND, OCR_VOLTAGES | (v2 ? OCR_HCS : 0U), PBL_MMC_RSP_R3,
                      &ocr);
    if (ret != 0) {
      return ret;
    }

    if ((ocr & OCR_BUSY) != 0U) {
      mmc->state->high_capacity = (ocr & OCR_HCS) != 0U;
      return 0;
    }

    if (pbl_uptime_ms() - start > OP_COND_TIMEOUT_MS) {
      return -ETIMEDOUT;
    }

    pbl_sleep_ms(OP_COND_POLL_MS);
  }
}

static int prv_identify(const struct pbl_disk_mmc *mmc) {
  struct pbl_disk_mmc_state *state = mmc->state;
  struct pbl_mmc_caps caps;
  struct pbl_mmc_cmd cmd;
  uint32_t resp;
  bool v2;
  int ret;

  pbl_mmc_get_caps(mmc->host, &caps);

  ret = prv_set_ios(mmc, CLOCK_INIT_HZ, 1U);
  if (ret != 0) {
    return ret;
  }
  pbl_sleep_ms(POWER_UP_MS);

  state->rca = 0U;
  ret = prv_cmd(mmc, SD_GO_IDLE_STATE, 0U, PBL_MMC_RSP_NONE, nullptr);
  if (ret != 0) {
    return ret;
  }

  ret = prv_cmd(mmc, SD_SEND_IF_COND, IF_COND_ARG, PBL_MMC_RSP_R7, &resp);
  if (ret == 0 && (resp & IF_COND_MASK) != IF_COND_ARG) {
    return -EIO;
  }
  if (ret != 0 && ret != -ETIMEDOUT) {
    return ret;
  }
  v2 = (ret == 0);

  // Nothing answers without a card
  ret = prv_op_cond(mmc, v2);
  if (ret == -ETIMEDOUT) {
    return -ENODEV;
  }
  if (ret != 0) {
    return ret;
  }

  cmd = (struct pbl_mmc_cmd){.opcode = SD_ALL_SEND_CID, .flags = PBL_MMC_RSP_R2};
  ret = pbl_mmc_request(mmc->host, &cmd, nullptr);
  if (ret != 0) {
    return ret;
  }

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
  state->sector_count = prv_csd_sectors(cmd.resp);

  ret = prv_cmd_r1(mmc, SD_SELECT_CARD, (uint32_t)state->rca << 16, PBL_MMC_RSP_R1B, R1_ERRORS,
                   nullptr);
  if (ret != 0) {
    return ret;
  }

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

  ret = prv_set_ios(mmc, prv_high_speed(mmc, cmd.resp), PBL_MIN(caps.bus_width, 4U));
  if (ret != 0) {
    return ret;
  }

  PBL_LOG_DBG("%s: SD%s card, %" PRIu32 " sectors", mmc->disk.dev.name,
              state->high_capacity ? "HC/XC" : "SC", state->sector_count);

  return 0;
}

static int prv_init(const struct pbl_disk *disk) {
  const struct pbl_disk_mmc *mmc = prv_mmc(disk);
  int ret;

  ret = pbl_mmc_claim(mmc->host);
  if (ret != 0) {
    return ret;
  }

  ret = prv_identify(mmc);
  if (ret != 0) {
    (void)pbl_mmc_set_ios(mmc->host, &(const struct pbl_mmc_ios){.bus_width = 1U});
  }

  pbl_mmc_release(mmc->host);

  return ret;
}

static int prv_get_info(const struct pbl_disk *disk, struct pbl_disk_info *info) {
  const struct pbl_disk_mmc *mmc = prv_mmc(disk);

  *info = (struct pbl_disk_info){
    .sector_size = SECTOR_SIZE,
    .sector_count = mmc->state->sector_count,
  };

  return 0;
}

static int prv_transfer_locked(const struct pbl_disk_mmc *mmc, uint32_t sector, uint32_t count,
                               void *buf, bool write) {
  struct pbl_mmc_caps caps;
  int ret;

  pbl_mmc_get_caps(mmc->host, &caps);

  while (count > 0U) {
    const uint32_t blocks = PBL_MIN(count, caps.max_blocks);
    // Cards may flag reads of the last block out of range
    const uint32_t errors = (!write && sector + blocks == mmc->state->sector_count)
                                ? (R1_ERRORS & ~R1_OUT_OF_RANGE)
                                : R1_ERRORS;
    struct pbl_mmc_cmd cmd = {
      .arg = mmc->state->high_capacity ? sector : sector * SECTOR_SIZE,
      .flags = PBL_MMC_RSP_R1,
    };
    const struct pbl_mmc_data data = {
      .buf = buf,
      .blksz = SECTOR_SIZE,
      .blocks = blocks,
      .write = write,
    };
    int stop_ret = 0;

    if (write) {
      cmd.opcode = (blocks > 1U) ? SD_WRITE_MULTIPLE_BLOCK : SD_WRITE_BLOCK;
    } else {
      cmd.opcode = (blocks > 1U) ? SD_READ_MULTIPLE_BLOCK : SD_READ_SINGLE_BLOCK;
    }

    ret = pbl_mmc_request(mmc->host, &cmd, &data);
    if (blocks > 1U) {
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

    sector += blocks;
    count -= blocks;
    buf = (uint8_t *)buf + blocks * SECTOR_SIZE;
  }

  return 0;
}

static int prv_transfer(const struct pbl_disk *disk, uint32_t sector, uint32_t count, void *buf,
                        bool write) {
  const struct pbl_disk_mmc *mmc = prv_mmc(disk);
  int ret;

  ret = pbl_mmc_claim(mmc->host);
  if (ret != 0) {
    return ret;
  }

  ret = prv_transfer_locked(mmc, sector, count, buf, write);
  pbl_mmc_release(mmc->host);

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
