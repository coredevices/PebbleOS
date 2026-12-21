/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/mmc/sdio.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(driver_mmc, CONFIG_DRIVER_MMC_LOG_LEVEL);

#define SD_GO_IDLE_STATE      0U
#define SD_SEND_RELATIVE_ADDR 3U
#define SD_IO_SEND_OP_COND    5U
#define SD_SELECT_CARD        7U
#define SD_IO_RW_DIRECT       52U
#define SD_IO_RW_EXTENDED     53U

#define OCR_VOLTAGES   0x00ff8000U
#define R4_READY       PBL_BIT(31)
#define R4_NUM_FUNCS   PBL_GENMASK(30, 28)
#define R4_OCR         PBL_GENMASK(23, 0)
#define R5_ERRORS      (PBL_BIT(15) | PBL_BIT(14) | PBL_BIT(11) | PBL_BIT(9) | PBL_BIT(8))
#define R5_DATA        PBL_GENMASK(7, 0)
#define RW_WRITE       PBL_BIT(31)
#define RW_FN          PBL_GENMASK(30, 28)
#define RW_BLOCK_MODE  PBL_BIT(27)
#define RW_INCR        PBL_BIT(26)
#define RW_ADDR        PBL_GENMASK(25, 9)
#define RW_DIRECT_DATA PBL_GENMASK(7, 0)
#define RW_COUNT       PBL_GENMASK(8, 0)

#define CCCR_IO_ENABLE    0x02U
#define CCCR_IO_READY     0x03U
#define CCCR_INT_ENABLE   0x04U
#define CCCR_IO_ABORT     0x06U
#define CCCR_BUS_IF       0x07U
#define CCCR_CAPS         0x08U
#define CCCR_CIS_PTR      0x09U
#define CCCR_SPEED        0x13U
#define FBR_BASE(fn)      ((uint32_t)(fn) * 0x100U)
#define FBR_BLKSZ         0x10U
#define FBR_IF_MASK       PBL_GENMASK(3, 0)
#define INT_ENABLE_MASTER PBL_BIT(0)
#define IO_ABORT_RESET    PBL_BIT(3)
#define BUS_IF_WIDTH_MASK PBL_GENMASK(1, 0)
#define BUS_IF_WIDTH_4    2U
#define BUS_IF_CD_DISABLE PBL_BIT(7)
#define CAPS_SMB          PBL_BIT(1)
#define CAPS_LSC          PBL_BIT(6)
#define CAPS_4BLS         PBL_BIT(7)
#define SPEED_SHS         PBL_BIT(0)
#define SPEED_EHS         PBL_BIT(1)

#define CISTPL_NULL   0x00U
#define CISTPL_MANFID 0x20U
#define CISTPL_END    0xffU
#define CIS_MAX_BYTES 256U

#define BYTE_MODE_MAX 512U

static const uint32_t s_init_hz[] = {400000U, 300000U, 200000U, 100000U};

#define CLOCK_LS_HZ 400000U
#define CLOCK_FS_HZ 25000000U
#define CLOCK_HS_HZ 50000000U

#define POWER_UP_MS        10U
#define OP_COND_TIMEOUT_MS 1000U
#define OP_COND_POLL_MS    10U
#define IO_READY_POLL_MS   1U

static int prv_cmd(struct pbl_sdio_card *card, uint8_t opcode, uint32_t arg, uint32_t flags,
                   const struct pbl_mmc_data *data, uint32_t *resp) {
  struct pbl_mmc_cmd cmd = {
    .opcode = opcode,
    .arg = arg,
    .flags = flags,
  };
  int ret;

  ret = pbl_mmc_request(card->host, &cmd, data);
  if (ret != 0) {
    return ret;
  }

  if (resp != nullptr) {
    *resp = cmd.resp[0];
  }

  return 0;
}

static int prv_rw_direct(struct pbl_sdio_card *card, bool write, uint8_t fn, uint32_t addr,
                         uint8_t in, uint8_t *out) {
  uint32_t arg = PBL_FIELD_PREP(RW_FN, fn) | PBL_FIELD_PREP(RW_ADDR, addr);
  uint32_t resp;
  int ret;

  if (write) {
    arg |= RW_WRITE | PBL_FIELD_PREP(RW_DIRECT_DATA, in);
  }

  ret = prv_cmd(card, SD_IO_RW_DIRECT, arg, PBL_MMC_RSP_R1, nullptr, &resp);
  if (ret != 0) {
    return ret;
  }

  if ((resp & R5_ERRORS) != 0U) {
    return -EIO;
  }

  if (out != nullptr) {
    *out = (uint8_t)PBL_FIELD_GET(R5_DATA, resp);
  }

  return 0;
}

static int prv_rw_extended(struct pbl_sdio_card *card, bool write, uint8_t fn, uint32_t addr,
                           bool incr, void *buf, uint32_t blksz, uint32_t blocks, bool block_mode) {
  const struct pbl_mmc_data data = {
    .buf = buf,
    .blksz = blksz,
    .blocks = blocks,
    .write = write,
  };
  uint32_t arg = PBL_FIELD_PREP(RW_FN, fn) | PBL_FIELD_PREP(RW_ADDR, addr);
  uint32_t resp;
  int ret;

  if (write) {
    arg |= RW_WRITE;
  }
  if (incr) {
    arg |= RW_INCR;
  }
  if (block_mode) {
    arg |= RW_BLOCK_MODE | PBL_FIELD_PREP(RW_COUNT, blocks);
  } else {
    arg |= PBL_FIELD_PREP(RW_COUNT, blksz % BYTE_MODE_MAX);
  }

  ret = prv_cmd(card, SD_IO_RW_EXTENDED, arg, PBL_MMC_RSP_R1, &data, &resp);
  if (ret != 0) {
    return ret;
  }

  return ((resp & R5_ERRORS) != 0U) ? -EIO : 0;
}

static int prv_rw(struct pbl_sdio_card *card, bool write, uint8_t fn, uint32_t addr, void *buf,
                  size_t len, uint32_t flags) {
  const bool incr = (flags & PBL_SDIO_INCR) != 0U;
  struct pbl_mmc_caps caps;
  bool block_mode;
  uint8_t *pos = buf;
  int ret;

  if (fn >= PBL_SDIO_MAX_FUNCS || len == 0U || (len % 4U) != 0U) {
    return -EINVAL;
  }

  ret = pbl_mmc_claim(card->host);
  if (ret != 0) {
    return ret;
  }

  pbl_mmc_get_caps(card->host, &caps);

  // What fits in one byte mode transfer goes in byte mode, as cards expect
  block_mode =
      card->multi_block && card->blksz[fn] != 0U && len > PBL_MIN(card->blksz[fn], BYTE_MODE_MAX);

  while (ret == 0 && len > 0U) {
    const uint32_t blksz = card->blksz[fn];
    uint32_t chunk;

    if (block_mode && len >= blksz) {
      const uint32_t blocks =
          PBL_MIN(PBL_MIN(len / blksz, caps.max_blocks), PBL_FIELD_GET(RW_COUNT, UINT32_MAX));

      chunk = blocks * blksz;
      ret = prv_rw_extended(card, write, fn, addr, incr, pos, blksz, blocks, true);
    } else {
      chunk = PBL_MIN(len, PBL_MIN((blksz != 0U) ? blksz : BYTE_MODE_MAX, BYTE_MODE_MAX));
      ret = prv_rw_extended(card, write, fn, addr, incr, pos, chunk, 1U, false);
    }

    pos += chunk;
    len -= chunk;
    if (incr) {
      addr += chunk;
    }
  }

  pbl_mmc_release(card->host);

  return ret;
}

static int prv_set_ios(struct pbl_sdio_card *card, uint32_t clock_hz, uint8_t bus_width) {
  const struct pbl_mmc_ios ios = {
    .clock_hz = clock_hz,
    .bus_width = bus_width,
    .power = true,
  };

  return pbl_mmc_set_ios(card->host, &ios);
}

static int prv_select(struct pbl_sdio_card *card) {
  uint32_t resp;
  int ret;

  ret = prv_cmd(card, SD_SEND_RELATIVE_ADDR, 0U, PBL_MMC_RSP_R6, nullptr, &resp);
  if (ret != 0) {
    return ret;
  }
  card->rca = (uint16_t)(resp >> 16);

  return prv_cmd(card, SD_SELECT_CARD, (uint32_t)card->rca << 16, PBL_MMC_RSP_R1B, nullptr,
                 nullptr);
}

// A card that stayed powered through a reset of the host may ignore the I/O reset: it is past
// its operating conditions, which it no longer answers, and may still be selected
static int prv_take_over(struct pbl_sdio_card *card) {
  uint8_t val;
  int ret;

  (void)prv_cmd(card, SD_SELECT_CARD, 0U, PBL_MMC_RSP_NONE, nullptr, nullptr);

  ret = prv_select(card);
  if (ret != 0) {
    return -ENODEV;
  }

  for (uint8_t fn = 1U; fn < PBL_SDIO_MAX_FUNCS; fn++) {
    if (prv_rw_direct(card, false, 0U, FBR_BASE(fn), 0U, &val) != 0 || (val & FBR_IF_MASK) == 0U) {
      break;
    }
    card->num_funcs = fn;
  }

  if (card->num_funcs == 0U) {
    return -ENODEV;
  }

  // Back to the single data line the identification ends with
  ret = prv_rw_direct(card, false, 0U, CCCR_BUS_IF, 0U, &val);
  if (ret != 0) {
    return ret;
  }

  return prv_rw_direct(card, true, 0U, CCCR_BUS_IF, (uint8_t)(val & ~BUS_IF_WIDTH_MASK), nullptr);
}

static int prv_identify(struct pbl_sdio_card *card, uint32_t init_hz) {
  const uint64_t start = pbl_uptime_ms();
  uint32_t resp;
  uint32_t ocr;
  int ret;

  ret = pbl_mmc_set_ios(card->host, &(const struct pbl_mmc_ios){.bus_width = 1U});
  if (ret != 0) {
    return ret;
  }
  pbl_sleep_ms(POWER_UP_MS);

  ret = prv_set_ios(card, init_hz, 1U);
  if (ret != 0) {
    return ret;
  }
  pbl_sleep_ms(POWER_UP_MS);

  // A card left running by a warm reset still answers at its address: reset its I/O part
  (void)prv_rw_direct(card, true, 0U, CCCR_IO_ABORT, IO_ABORT_RESET, nullptr);
  (void)prv_cmd(card, SD_GO_IDLE_STATE, 0U, PBL_MMC_RSP_NONE, nullptr, nullptr);
  pbl_sleep_ms(POWER_UP_MS);

  ret = prv_cmd(card, SD_IO_SEND_OP_COND, 0U, PBL_MMC_RSP_R3, nullptr, &resp);
  if (ret != 0) {
    return prv_take_over(card);
  }

  ocr = PBL_FIELD_GET(R4_OCR, resp) & OCR_VOLTAGES;
  if (ocr == 0U || PBL_FIELD_GET(R4_NUM_FUNCS, resp) == 0U) {
    return -ENODEV;
  }

  for (;;) {
    ret = prv_cmd(card, SD_IO_SEND_OP_COND, ocr, PBL_MMC_RSP_R3, nullptr, &resp);
    if (ret != 0) {
      return ret;
    }
    if ((resp & R4_READY) != 0U) {
      break;
    }
    if (pbl_uptime_ms() - start > OP_COND_TIMEOUT_MS) {
      return -ETIMEDOUT;
    }
    pbl_sleep_ms(OP_COND_POLL_MS);
  }

  card->num_funcs = (uint8_t)PBL_FIELD_GET(R4_NUM_FUNCS, resp);

  return prv_select(card);
}

static int prv_read_manfid(struct pbl_sdio_card *card) {
  uint32_t ptr = 0U;
  uint8_t val;
  int ret;

  for (uint32_t i = 0U; i < 3U; i++) {
    ret = prv_rw_direct(card, false, 0U, CCCR_CIS_PTR + i, 0U, &val);
    if (ret != 0) {
      return ret;
    }
    ptr |= (uint32_t)val << (i * 8U);
  }

  for (uint32_t end = ptr + CIS_MAX_BYTES; ptr < end;) {
    uint8_t code;
    uint8_t link;

    ret = prv_rw_direct(card, false, 0U, ptr++, 0U, &code);
    if (ret != 0) {
      return ret;
    }
    if (code == CISTPL_END) {
      break;
    }
    if (code == CISTPL_NULL) {
      continue;
    }

    ret = prv_rw_direct(card, false, 0U, ptr++, 0U, &link);
    if (ret != 0) {
      return ret;
    }
    if (link == 0xffU) {
      break;
    }

    if (code == CISTPL_MANFID && link >= 4U) {
      uint8_t id[4];

      for (uint32_t i = 0U; i < sizeof(id); i++) {
        ret = prv_rw_direct(card, false, 0U, ptr + i, 0U, &id[i]);
        if (ret != 0) {
          return ret;
        }
      }
      card->vendor = (uint16_t)(id[0] | ((uint16_t)id[1] << 8));
      card->device = (uint16_t)(id[2] | ((uint16_t)id[3] << 8));
      return 0;
    }

    ptr += link;
  }

  return 0;
}

static int prv_bring_up(struct pbl_sdio_card *card, uint32_t max_hz) {
  struct pbl_mmc_caps host;
  uint32_t clock_hz = CLOCK_FS_HZ;
  uint8_t bus_width = 1U;
  uint8_t caps;
  uint8_t speed;
  int ret;

  pbl_mmc_get_caps(card->host, &host);

  ret = prv_rw_direct(card, false, 0U, CCCR_CAPS, 0U, &caps);
  if (ret != 0) {
    return ret;
  }
  card->multi_block = (caps & CAPS_SMB) != 0U;

  if (host.bus_width >= 4U && ((caps & CAPS_LSC) == 0U || (caps & CAPS_4BLS) != 0U)) {
    uint8_t bus_if;

    ret = prv_rw_direct(card, false, 0U, CCCR_BUS_IF, 0U, &bus_if);
    if (ret != 0) {
      return ret;
    }
    bus_if = (uint8_t)((bus_if & ~BUS_IF_WIDTH_MASK) | BUS_IF_WIDTH_4 | BUS_IF_CD_DISABLE);
    ret = prv_rw_direct(card, true, 0U, CCCR_BUS_IF, bus_if, nullptr);
    if (ret != 0) {
      return ret;
    }
    bus_width = 4U;
  }

  if ((caps & CAPS_LSC) != 0U) {
    clock_hz = CLOCK_LS_HZ;
  } else {
    bool high_speed =
        (host.flags & PBL_MMC_CAP_SD_HIGHSPEED) != 0U && (max_hz == 0U || max_hz > CLOCK_FS_HZ);

    // A card left initialised keeps the timing of its last user
    ret = prv_rw_direct(card, false, 0U, CCCR_SPEED, 0U, &speed);
    if (ret != 0) {
      return ret;
    }
    if ((speed & SPEED_SHS) != 0U && high_speed != ((speed & SPEED_EHS) != 0U)) {
      speed = high_speed ? (speed | SPEED_EHS) : (speed & ~SPEED_EHS);
      ret = prv_rw_direct(card, true, 0U, CCCR_SPEED, speed, nullptr);
      if (ret != 0) {
        return ret;
      }
    }
    if ((speed & SPEED_EHS) != 0U) {
      clock_hz = CLOCK_HS_HZ;
    }
  }

  clock_hz = PBL_MIN(clock_hz, host.max_hz);
  if (max_hz != 0U) {
    clock_hz = PBL_MIN(clock_hz, max_hz);
  }
  card->clock_hz = clock_hz;

  ret = prv_set_ios(card, clock_hz, bus_width);
  if (ret != 0) {
    return ret;
  }

  ret = prv_rw_direct(card, true, 0U, CCCR_IO_ENABLE, 0U, nullptr);
  if (ret != 0) {
    return ret;
  }

  return prv_read_manfid(card);
}

int pbl_sdio_attach(const struct pbl_mmc_host *host, struct pbl_sdio_card *card, uint32_t max_hz) {
  int ret;

  memset(card, 0, sizeof(*card));
  card->host = host;

  ret = pbl_mmc_claim(host);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(s_init_hz); i++) {
    ret = prv_identify(card, s_init_hz[i]);
    if (ret == 0 || ret == -ENODEV) {
      break;
    }
  }

  if (ret == 0) {
    ret = prv_bring_up(card, max_hz);
  }

  if (ret != 0) {
    (void)pbl_mmc_set_ios(host, &(const struct pbl_mmc_ios){.bus_width = 1U});
  }

  pbl_mmc_release(host);

  if (ret == 0) {
    PBL_LOG_DBG("SDIO card %04x:%04x, %u functions, %lu Hz", card->vendor, card->device,
                card->num_funcs, (unsigned long)card->clock_hz);
  }

  return ret;
}

void pbl_sdio_detach(struct pbl_sdio_card *card) {
  if (pbl_mmc_claim(card->host) != 0) {
    return;
  }

  (void)pbl_mmc_sdio_irq_enable(card->host, nullptr, nullptr);
  (void)pbl_mmc_set_ios(card->host, &(const struct pbl_mmc_ios){.bus_width = 1U});
  pbl_mmc_release(card->host);
}

static int prv_direct(struct pbl_sdio_card *card, bool write, uint8_t fn, uint32_t addr, uint8_t in,
                      uint8_t *out) {
  int ret;

  if (fn >= PBL_SDIO_MAX_FUNCS) {
    return -EINVAL;
  }

  ret = pbl_mmc_claim(card->host);
  if (ret != 0) {
    return ret;
  }

  ret = prv_rw_direct(card, write, fn, addr, in, out);
  pbl_mmc_release(card->host);

  return ret;
}

int pbl_sdio_readb(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, uint8_t *val) {
  return prv_direct(card, false, fn, addr, 0U, val);
}

int pbl_sdio_writeb(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, uint8_t val) {
  return prv_direct(card, true, fn, addr, val, nullptr);
}

int pbl_sdio_read(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, void *buf, size_t len,
                  uint32_t flags) {
  return prv_rw(card, false, fn, addr, buf, len, flags);
}

int pbl_sdio_write(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, const void *buf,
                   size_t len, uint32_t flags) {
  return prv_rw(card, true, fn, addr, (void *)buf, len, flags);
}

int pbl_sdio_set_block_size(struct pbl_sdio_card *card, uint8_t fn, uint16_t blksz) {
  int ret;

  if (fn >= PBL_SDIO_MAX_FUNCS || blksz == 0U || (blksz % 4U) != 0U) {
    return -EINVAL;
  }

  ret = pbl_sdio_writeb(card, 0U, FBR_BASE(fn) + FBR_BLKSZ, (uint8_t)(blksz & 0xffU));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_sdio_writeb(card, 0U, FBR_BASE(fn) + FBR_BLKSZ + 1U, (uint8_t)(blksz >> 8));
  if (ret != 0) {
    return ret;
  }

  card->blksz[fn] = blksz;

  return 0;
}

static int prv_modify(struct pbl_sdio_card *card, uint32_t addr, uint8_t clear, uint8_t set) {
  uint8_t val;
  int ret;

  ret = pbl_mmc_claim(card->host);
  if (ret != 0) {
    return ret;
  }

  ret = prv_rw_direct(card, false, 0U, addr, 0U, &val);
  if (ret == 0) {
    ret = prv_rw_direct(card, true, 0U, addr, (uint8_t)((val & ~clear) | set), nullptr);
  }

  pbl_mmc_release(card->host);

  return ret;
}

int pbl_sdio_enable_func(struct pbl_sdio_card *card, uint8_t fn, uint32_t timeout_ms) {
  const uint64_t start = pbl_uptime_ms();
  uint8_t ready;
  int ret;

  if (fn == 0U || fn > card->num_funcs) {
    return -EINVAL;
  }

  ret = prv_modify(card, CCCR_IO_ENABLE, 0U, (uint8_t)PBL_BIT(fn));
  if (ret != 0) {
    return ret;
  }

  for (;;) {
    ret = pbl_sdio_readb(card, 0U, CCCR_IO_READY, &ready);
    if (ret != 0) {
      return ret;
    }
    if ((ready & PBL_BIT(fn)) != 0U) {
      return 0;
    }
    if (pbl_uptime_ms() - start > timeout_ms) {
      return -ETIMEDOUT;
    }
    pbl_sleep_ms(IO_READY_POLL_MS);
  }
}

int pbl_sdio_disable_func(struct pbl_sdio_card *card, uint8_t fn) {
  if (fn == 0U || fn > card->num_funcs) {
    return -EINVAL;
  }

  return prv_modify(card, CCCR_IO_ENABLE, (uint8_t)PBL_BIT(fn), 0U);
}

int pbl_sdio_enable_func_irq(struct pbl_sdio_card *card, uint8_t fn, bool enable) {
  if (fn == 0U || fn > card->num_funcs) {
    return -EINVAL;
  }

  if (enable) {
    return prv_modify(card, CCCR_INT_ENABLE, 0U, (uint8_t)(PBL_BIT(fn) | INT_ENABLE_MASTER));
  }

  return prv_modify(card, CCCR_INT_ENABLE, (uint8_t)PBL_BIT(fn), 0U);
}
