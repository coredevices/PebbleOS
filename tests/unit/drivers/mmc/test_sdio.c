/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/intc.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/drivers/mmc/sdio.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <fake_work.h>
#include <pbl_test.h>

#define VENDOR    0x5a17U
#define DEVICE    0xc0deU
#define NUM_FUNCS 2U
#define OLD_RCA   0x1234U

#define OCR_VOLTAGES 0x00ff8000U
#define R4_READY     (1U << 31)

#define R5_OUT_OF_RANGE    (1U << 8)
#define R5_FUNCTION_NUMBER (1U << 9)
#define R5_ERROR           (1U << 11)
#define R5_STATE_CMD       (1U << 12)
#define R5_STATE_TRN       (2U << 12)
#define R5_ILLEGAL_COMMAND (1U << 14)
#define R5_COM_CRC_ERROR   (1U << 15)

#define RW_WRITE (1U << 31)
#define RW_BLOCK (1U << 27)
#define RW_INCR  (1U << 26)

#define RW_ARG(fn, addr, count) (((uint32_t)(fn) << 28) | ((uint32_t)(addr) << 9) | (count))

#define CCCR_IO_ENABLE  0x02U
#define CCCR_IO_READY   0x03U
#define CCCR_INT_ENABLE 0x04U
#define CCCR_IO_ABORT   0x06U
#define CCCR_BUS_IF     0x07U
#define CCCR_CAPS       0x08U
#define CCCR_CIS_PTR    0x09U
#define CCCR_SPEED      0x13U
#define FBR_BLKSZ       0x10U

#define IO_ABORT_RESET 0x08U
#define BUS_IF_WIDTH   0x03U
#define BUS_IF_4BIT    0x02U
#define BUS_IF_CD_OFF  0x80U
#define CAPS_SMB       0x02U
#define CAPS_LSC       0x40U
#define CAPS_4BLS      0x80U
#define SPEED_SHS      0x01U
#define SPEED_EHS      0x02U

#define CIS_ADDR   0x1000U
#define CIS_MANFID (CIS_ADDR + 5U)
#define FN0_SIZE   0x1100U
#define FN_SIZE    0x2000U

enum card_state {
  CARD_IDLE,
  CARD_READY,
  CARD_STBY,
  CARD_CMD,
};

static struct {
  bool present;
  bool self_powered;
  bool ignores_reset;
  uint32_t ocr;
  uint8_t num_funcs;
  uint32_t busy_polls;
  uint8_t ready_polls;
  uint8_t never_ready;
  enum card_state state;
  uint16_t rca;
  uint32_t io_resets;
  uint8_t ready_wait[NUM_FUNCS + 1U];
  uint8_t fn0[FN0_SIZE];
  uint32_t cccr_writes[0x20];
  uint8_t mem[NUM_FUNCS][FN_SIZE];
  uint8_t fifo[NUM_FUNCS][FN_SIZE];
  uint32_t fifo_wr[NUM_FUNCS];
  uint32_t fifo_rd[NUM_FUNCS];
  uint32_t r5_flags;
  uint8_t r5_opcode;
  uint32_t r5_skip;
} s_card;

struct request {
  uint8_t opcode;
  uint32_t arg;
  uint32_t flags;
};

struct xfer {
  uint32_t arg;
  uint32_t blksz;
  uint32_t blocks;
};

static struct {
  struct pbl_mmc_ios ios;
  uint32_t ios_calls;
  int ios_ret;
  uint32_t requests;
  struct request log[16];
  uint32_t count[64];
  uint32_t probe_hz[8];
  uint32_t probes;
  struct xfer xfers[8];
  uint32_t num_xfers;
  int fail_ret;
  uint8_t fail_opcode;
  uint32_t fail_skip;
  bool irq_enabled;
  uint32_t irqs;
} s_host;

static uint64_t s_now_ms;

uint64_t pbl_uptime_ms(void) {
  return s_now_ms;
}

void pbl_sleep_ms(uint32_t ms) {
  s_now_ms += ms;
}

// The hosts have no card detect pin
int pbl_gpio_configure(const struct pbl_gpio *gpio, uint32_t flags) {
  return -ENOTSUP;
}

int pbl_gpio_get(const struct pbl_gpio *gpio) {
  return -ENOTSUP;
}

int pbl_gpio_to_irq(const struct pbl_gpio *gpio, uint32_t type, struct pbl_irq_spec *spec) {
  return -ENOTSUP;
}

int pbl_intc_request(const struct pbl_irq_spec *spec, pbl_intc_handler_t handler, void *arg) {
  return -ENOTSUP;
}

int pbl_intc_enable(const struct pbl_irq_spec *spec) {
  return -ENOTSUP;
}

int pbl_intc_disable(const struct pbl_irq_spec *spec) {
  return -ENOTSUP;
}

static void prv_card_reset(void) {
  s_card.state = CARD_IDLE;
  s_card.rca = 0U;
  s_card.fn0[CCCR_IO_ENABLE] = 0U;
  s_card.fn0[CCCR_IO_READY] = 0U;
  s_card.fn0[CCCR_INT_ENABLE] = 0U;
  s_card.fn0[CCCR_BUS_IF] = 0U;
  s_card.fn0[CCCR_SPEED] &= SPEED_SHS;
  for (uint32_t fn = 0U; fn <= NUM_FUNCS; fn++) {
    s_card.fn0[fn * 0x100U + FBR_BLKSZ] = 0U;
    s_card.fn0[fn * 0x100U + FBR_BLKSZ + 1U] = 0U;
  }
}

static uint8_t prv_funcs_mask(void) {
  return (uint8_t)(((1U << (s_card.num_funcs + 1U)) - 1U) & ~1U);
}

static void prv_poll_ready(void) {
  for (uint8_t fn = 1U; fn <= s_card.num_funcs; fn++) {
    uint8_t bit = (uint8_t)(1U << fn);

    if ((s_card.fn0[CCCR_IO_ENABLE] & bit) == 0U || (s_card.fn0[CCCR_IO_READY] & bit) != 0U ||
        (s_card.never_ready & bit) != 0U) {
      continue;
    }
    if (s_card.ready_wait[fn] == 0U) {
      s_card.fn0[CCCR_IO_READY] |= bit;
    } else {
      s_card.ready_wait[fn]--;
    }
  }
}

static void prv_fn0_write(uint32_t addr, uint8_t val) {
  if (addr < PBL_ARRAY_SIZE(s_card.cccr_writes)) {
    s_card.cccr_writes[addr]++;
  }

  switch (addr) {
    case CCCR_IO_ENABLE: {
      uint8_t enabled = val & prv_funcs_mask();

      for (uint8_t fn = 1U; fn <= s_card.num_funcs; fn++) {
        if ((enabled & ~s_card.fn0[CCCR_IO_ENABLE] & (1U << fn)) != 0U) {
          s_card.ready_wait[fn] = s_card.ready_polls;
        }
      }
      s_card.fn0[CCCR_IO_ENABLE] = enabled;
      s_card.fn0[CCCR_IO_READY] &= enabled;
      break;
    }
    case CCCR_INT_ENABLE:
    case CCCR_BUS_IF:
      s_card.fn0[addr] = val;
      break;
    case CCCR_IO_ABORT:
      if ((val & IO_ABORT_RESET) != 0U && !s_card.ignores_reset) {
        s_card.io_resets++;
        prv_card_reset();
      }
      break;
    case CCCR_SPEED:
      if ((s_card.fn0[CCCR_SPEED] & SPEED_SHS) != 0U) {
        s_card.fn0[CCCR_SPEED] = (uint8_t)(SPEED_SHS | (val & SPEED_EHS));
      }
      break;
    default:
      if (addr < (NUM_FUNCS + 1U) * 0x100U && (addr & 0xfeU) == FBR_BLKSZ) {
        s_card.fn0[addr] = val;
      }
      break;
  }
}

static bool prv_func_ready(uint8_t fn) {
  return fn <= s_card.num_funcs && (s_card.fn0[CCCR_IO_READY] & (1U << fn)) != 0U;
}

static uint32_t prv_reg(uint8_t fn, uint32_t addr, bool write, uint8_t *val) {
  if (fn == 0U) {
    if (addr >= FN0_SIZE) {
      return R5_OUT_OF_RANGE;
    }
    if (write) {
      prv_fn0_write(addr, *val);
    } else {
      if (addr == CCCR_IO_READY) {
        prv_poll_ready();
      }
      *val = s_card.fn0[addr];
    }
    return 0U;
  }

  if (!prv_func_ready(fn)) {
    return R5_FUNCTION_NUMBER;
  }
  if (addr >= FN_SIZE) {
    return R5_OUT_OF_RANGE;
  }
  if (write) {
    s_card.mem[fn - 1U][addr] = *val;
  } else {
    *val = s_card.mem[fn - 1U][addr];
  }

  return 0U;
}

// A function register that does not move on is a FIFO
static uint32_t prv_fifo(uint8_t fn, bool write, uint8_t *val) {
  uint32_t idx = fn - 1U;

  if (!prv_func_ready(fn)) {
    return R5_FUNCTION_NUMBER;
  }
  if (write) {
    if (s_card.fifo_wr[idx] >= FN_SIZE) {
      return R5_OUT_OF_RANGE;
    }
    s_card.fifo[idx][s_card.fifo_wr[idx]++] = *val;
  } else {
    *val =
        (s_card.fifo_rd[idx] < s_card.fifo_wr[idx]) ? s_card.fifo[idx][s_card.fifo_rd[idx]++] : 0U;
  }

  return 0U;
}

static void prv_r5(struct pbl_mmc_cmd *cmd, uint32_t flags, uint8_t val) {
  if (s_card.r5_flags != 0U && cmd->opcode == s_card.r5_opcode) {
    if (s_card.r5_skip == 0U) {
      flags |= s_card.r5_flags;
      s_card.r5_flags = 0U;
    } else {
      s_card.r5_skip--;
    }
  }

  cmd->resp[0] = flags | val;
}

static void prv_check_timing(void) {
  if ((s_card.fn0[CCCR_CAPS] & CAPS_LSC) != 0U) {
    pbl_test_assert_le(s_host.ios.clock_hz, 400000U);
  } else if ((s_card.fn0[CCCR_SPEED] & SPEED_EHS) == 0U) {
    pbl_test_assert_le(s_host.ios.clock_hz, 25000000U);
  } else {
    pbl_test_assert_le(s_host.ios.clock_hz, 50000000U);
  }
}

static int prv_rw_direct(struct pbl_mmc_cmd *cmd, const struct pbl_mmc_data *data) {
  bool write = (cmd->arg & RW_WRITE) != 0U;
  uint8_t val = (uint8_t)cmd->arg;
  uint32_t flags;

  if (s_card.state != CARD_CMD) {
    return -ETIMEDOUT;
  }

  pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_R1);
  pbl_test_assert(data == nullptr);
  prv_check_timing();

  flags = prv_reg((cmd->arg >> 28) & 7U, (cmd->arg >> 9) & 0x1ffffU, write, &val);
  prv_r5(cmd, R5_STATE_CMD | flags, (flags == 0U) ? val : 0U);

  return 0;
}

static int prv_rw_extended(struct pbl_mmc_cmd *cmd, const struct pbl_mmc_data *data) {
  bool write = (cmd->arg & RW_WRITE) != 0U;
  bool incr = (cmd->arg & RW_INCR) != 0U;
  uint8_t fn = (cmd->arg >> 28) & 7U;
  uint32_t addr = (cmd->arg >> 9) & 0x1ffffU;
  uint32_t count = cmd->arg & 0x1ffU;
  uint32_t blksz = 0U;
  uint32_t flags = 0U;
  uint8_t *buf;

  if (s_card.state != CARD_CMD) {
    return -ETIMEDOUT;
  }

  pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_R1);
  pbl_test_assert(data != nullptr);
  pbl_test_assert_eq(data->write, write);
  pbl_test_assert_eq(s_host.ios.bus_width,
                     ((s_card.fn0[CCCR_BUS_IF] & BUS_IF_WIDTH) == BUS_IF_4BIT) ? 4U : 1U);
  prv_check_timing();

  if (s_host.num_xfers < PBL_ARRAY_SIZE(s_host.xfers)) {
    s_host.xfers[s_host.num_xfers] = (struct xfer){
      .arg = cmd->arg,
      .blksz = data->blksz,
      .blocks = data->blocks,
    };
  }
  s_host.num_xfers++;

  if (fn <= NUM_FUNCS) {
    blksz = s_card.fn0[fn * 0x100U + FBR_BLKSZ] |
            ((uint32_t)s_card.fn0[fn * 0x100U + FBR_BLKSZ + 1U] << 8);
  }

  if ((cmd->arg & RW_BLOCK) != 0U) {
    pbl_test_assert((s_card.fn0[CCCR_CAPS] & CAPS_SMB) != 0U);
    pbl_test_assert_ne(count, 0U);
    pbl_test_assert_ne(blksz, 0U);
    pbl_test_assert_eq(data->blksz, blksz);
    pbl_test_assert_eq(data->blocks, count);
  } else {
    pbl_test_assert_eq(data->blksz, (count == 0U) ? 512U : count);
    pbl_test_assert_eq(data->blocks, 1U);
    if (blksz != 0U) {
      pbl_test_assert_le(data->blksz, blksz);
    }
  }

  buf = data->buf;
  for (uint32_t i = 0U; i < data->blksz * data->blocks && flags == 0U; i++) {
    if (incr || fn == 0U) {
      flags = prv_reg(fn, incr ? addr + i : addr, write, &buf[i]);
    } else {
      flags = prv_fifo(fn, write, &buf[i]);
    }
  }
  prv_r5(cmd, R5_STATE_TRN | flags, 0U);

  return 0;
}

static int prv_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                       const struct pbl_mmc_data *data) {
  pbl_test_assert_eq(s_host.ios.power, true);
  pbl_test_assert_lt(cmd->opcode, PBL_ARRAY_SIZE(s_host.count));

  if (s_host.requests < PBL_ARRAY_SIZE(s_host.log)) {
    s_host.log[s_host.requests] = (struct request){
      .opcode = cmd->opcode,
      .arg = cmd->arg,
      .flags = cmd->flags,
    };
  }
  s_host.requests++;
  s_host.count[cmd->opcode]++;

  if (cmd->opcode == 5U && cmd->arg == 0U) {
    pbl_test_assert_eq(s_host.ios.bus_width, 1U);
    if (s_host.probes < PBL_ARRAY_SIZE(s_host.probe_hz)) {
      s_host.probe_hz[s_host.probes] = s_host.ios.clock_hz;
    }
    s_host.probes++;
  }

  if (s_host.fail_ret != 0 && cmd->opcode == s_host.fail_opcode) {
    if (s_host.fail_skip == 0U) {
      int ret = s_host.fail_ret;

      s_host.fail_ret = 0;
      return ret;
    }
    s_host.fail_skip--;
  }

  if (!s_card.present) {
    return (cmd->flags & PBL_MMC_RSP_PRESENT) != 0U ? -ETIMEDOUT : 0;
  }

  switch (cmd->opcode) {
    case 0U:
      pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_NONE);
      return 0;
    case 3U:
      pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_R6);
      if (s_card.state != CARD_READY && s_card.state != CARD_STBY) {
        return -ETIMEDOUT;
      }
      s_card.rca++;
      s_card.state = CARD_STBY;
      cmd->resp[0] = (uint32_t)s_card.rca << 16;
      return 0;
    case 5U:
      pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_R3);
      pbl_test_assert_le(s_host.ios.clock_hz, 400000U);
      if (s_card.state != CARD_IDLE && s_card.state != CARD_READY) {
        return -ETIMEDOUT;
      }
      cmd->resp[0] = s_card.ocr | ((uint32_t)s_card.num_funcs << 28);
      if (cmd->arg == 0U) {
        return 0;
      }
      pbl_test_assert_eq(cmd->arg, s_card.ocr & OCR_VOLTAGES);
      if (s_card.busy_polls > 0U) {
        if (s_card.busy_polls != UINT32_MAX) {
          s_card.busy_polls--;
        }
        return 0;
      }
      s_card.state = CARD_READY;
      cmd->resp[0] |= R4_READY;
      return 0;
    case 7U:
      if (cmd->arg == 0U) {
        pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_NONE);
        if (s_card.state == CARD_CMD) {
          s_card.state = CARD_STBY;
        }
        return 0;
      }
      pbl_test_assert_eq(cmd->flags, PBL_MMC_RSP_R1B);
      if (s_card.state < CARD_STBY || (cmd->arg >> 16) != s_card.rca) {
        return -ETIMEDOUT;
      }
      s_card.state = CARD_CMD;
      cmd->resp[0] = 0U;
      return 0;
    case 52U:
      return prv_rw_direct(cmd, data);
    case 53U:
      return prv_rw_extended(cmd, data);
    default:
      return -ETIMEDOUT;
  }
}

static int prv_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  s_host.ios_calls++;

  if (ios->power && s_host.ios_ret != 0) {
    return s_host.ios_ret;
  }
  if (!ios->power && !s_card.self_powered) {
    prv_card_reset();
  }
  s_host.ios = *ios;

  return 0;
}

static void prv_sdio_irq_enable(const struct pbl_mmc_host *host, bool enable) {
  s_host.irq_enabled = enable;
}

static const struct pbl_mmc_host_ops s_irq_ops = {
  .set_ios = prv_set_ios,
  .request = prv_request,
  .sdio_irq_enable = prv_sdio_irq_enable,
};

static const struct pbl_mmc_host_ops s_ops = {
  .set_ios = prv_set_ios,
  .request = prv_request,
};

PBL_MMC_HOST_STATE_DEFINE(s_wide);
static const struct pbl_mmc_host s_wide =
    PBL_MMC_HOST_INIT(s_wide, "wide", nullptr, &s_irq_ops, 100000000U, 4U, 8U,
                      PBL_MMC_CAP_SD_HIGHSPEED | PBL_MMC_CAP_SDIO_IRQ, 0U, PBL_GPIO_NONE);

PBL_MMC_HOST_STATE_DEFINE(s_narrow);
static const struct pbl_mmc_host s_narrow = PBL_MMC_HOST_INIT(
    s_narrow, "narrow", nullptr, &s_ops, 24000000U, 1U, 1024U, 0U, 0U, PBL_GPIO_NONE);

static uint8_t s_buf[5120] PBL_ALIGNED(PBL_MMC_DATA_ALIGN);
static uint8_t s_ref[5120] PBL_ALIGNED(PBL_MMC_DATA_ALIGN);

static void prv_irq_handler(const struct pbl_mmc_host *host, void *arg) {
  s_host.irqs++;
}

static void prv_clear_log(void) {
  s_host.requests = 0U;
  s_host.num_xfers = 0U;
  memset(s_host.log, 0, sizeof(s_host.log));
  memset(s_host.count, 0, sizeof(s_host.count));
  memset(s_host.xfers, 0, sizeof(s_host.xfers));
}

static void prv_fail(uint8_t opcode, uint32_t skip, int ret) {
  s_host.fail_opcode = opcode;
  s_host.fail_skip = skip;
  s_host.fail_ret = ret;
}

static void prv_r5_error(uint8_t opcode, uint32_t skip, uint32_t flags) {
  s_card.r5_opcode = opcode;
  s_card.r5_skip = skip;
  s_card.r5_flags = flags;
}

static void prv_leave_initialised(void) {
  s_card.self_powered = true;
  s_card.ignores_reset = true;
  s_card.state = CARD_CMD;
  s_card.rca = OLD_RCA;
  s_card.fn0[CCCR_IO_ENABLE] = 0x06U;
  s_card.fn0[CCCR_IO_READY] = 0x06U;
  s_card.fn0[CCCR_BUS_IF] = BUS_IF_CD_OFF | BUS_IF_4BIT;
  s_card.fn0[CCCR_SPEED] |= SPEED_EHS;
}

static void prv_attach(const struct pbl_mmc_host *host, struct pbl_sdio_card *card,
                       uint16_t blksz) {
  pbl_test_assert_eq(pbl_sdio_attach(host, card, 0U), 0);
  pbl_test_assert_eq(pbl_sdio_enable_func(card, 1U, 100U), 0);
  if (blksz != 0U) {
    pbl_test_assert_eq(pbl_sdio_set_block_size(card, 1U, blksz), 0);
  }
  prv_clear_log();
}

static void prv_fill(uint8_t *buf, size_t len, uint8_t seed) {
  for (size_t i = 0U; i < len; i++) {
    buf[i] = (uint8_t)(seed + i * 7U + (i >> 8));
  }
}

#define assert_xfer(i, arg_, blksz_, blocks_)              \
  do {                                                     \
    pbl_test_assert_eq(s_host.xfers[i].arg, (arg_));       \
    pbl_test_assert_eq(s_host.xfers[i].blksz, (blksz_));   \
    pbl_test_assert_eq(s_host.xfers[i].blocks, (blocks_)); \
  } while (0)

PBL_TEST_SETUP(sdio) {
  static const uint8_t cis[] = {
    0x00U,       0x21U, 0x02U,           0x0cU,       0x00U,
    0x20U,       0x04U, (uint8_t)VENDOR, VENDOR >> 8, (uint8_t)(DEVICE),
    DEVICE >> 8, 0xffU,
  };

  fake_mutex_reset(false);
  fake_work_cleanup();
  s_wide_device_state = (struct pbl_device_state){0};
  s_narrow_device_state = (struct pbl_device_state){0};
  memset(&s_card, 0, sizeof(s_card));
  memset(&s_host, 0, sizeof(s_host));
  memset(s_buf, 0, sizeof(s_buf));
  s_now_ms = 0U;

  s_card.present = true;
  s_card.ocr = 0x00300000U;
  s_card.num_funcs = NUM_FUNCS;
  s_card.busy_polls = 2U;
  s_card.fn0[CCCR_CAPS] = CAPS_SMB;
  s_card.fn0[CCCR_CIS_PTR] = (uint8_t)CIS_ADDR;
  s_card.fn0[CCCR_CIS_PTR + 1U] = (uint8_t)(CIS_ADDR >> 8);
  s_card.fn0[CCCR_SPEED] = SPEED_SHS;
  s_card.fn0[0x100U] = 0x07U;
  s_card.fn0[0x200U] = 0x02U;
  memcpy(&s_card.fn0[CIS_ADDR], cis, sizeof(cis));

  pbl_test_assert_eq(pbl_device_init(&s_wide.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_narrow.dev), 0);
}

PBL_TEST_TEARDOWN(sdio) {
  pbl_test_assert(fake_mutex_all_unlocked());
}

PBL_TEST(sdio, attach_identifies_the_card) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);

  pbl_test_assert_eq(s_host.log[0].opcode, 52U);
  pbl_test_assert_eq(s_host.log[0].arg, RW_WRITE | RW_ARG(0U, CCCR_IO_ABORT, IO_ABORT_RESET));
  pbl_test_assert_eq(s_host.log[1].opcode, 0U);
  pbl_test_assert_eq(s_host.log[2].opcode, 5U);
  pbl_test_assert_eq(s_host.log[2].arg, 0U);
  for (uint32_t i = 3U; i < 6U; i++) {
    pbl_test_assert_eq(s_host.log[i].opcode, 5U);
    pbl_test_assert_eq(s_host.log[i].arg, 0x00300000U);
  }
  pbl_test_assert_eq(s_host.log[6].opcode, 3U);
  pbl_test_assert_eq(s_host.log[7].opcode, 7U);
  pbl_test_assert_eq(s_host.log[7].arg, (uint32_t)s_card.rca << 16);
  pbl_test_assert_eq(s_host.count[3], 1U);
  pbl_test_assert_eq(s_host.count[5], 4U);
  pbl_test_assert_eq(s_host.count[7], 1U);
  pbl_test_assert_eq(s_host.probes, 1U);
  pbl_test_assert_eq(s_host.probe_hz[0], 400000U);

  pbl_test_assert_ptr_eq(card.host, &s_wide);
  pbl_test_assert_eq(card.vendor, VENDOR);
  pbl_test_assert_eq(card.device, DEVICE);
  pbl_test_assert_eq(card.num_funcs, NUM_FUNCS);
  pbl_test_assert_eq(card.clock_hz, 50000000U);

  pbl_test_assert_eq(s_card.state, CARD_CMD);
  pbl_test_assert_eq(s_host.ios.power, true);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 50000000U);
  pbl_test_assert_eq(s_card.fn0[CCCR_BUS_IF], BUS_IF_CD_OFF | BUS_IF_4BIT);
  pbl_test_assert_eq(s_card.fn0[CCCR_SPEED], SPEED_SHS | SPEED_EHS);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_IO_ENABLE], 1U);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0U);
}

PBL_TEST(sdio, attach_on_a_narrow_host) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_narrow, &card, 0U), 0);

  pbl_test_assert_eq(card.vendor, VENDOR);
  pbl_test_assert_eq(card.device, DEVICE);
  pbl_test_assert_eq(card.clock_hz, 24000000U);
  pbl_test_assert_eq(s_host.ios.power, true);
  pbl_test_assert_eq(s_host.ios.bus_width, 1U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 24000000U);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_BUS_IF], 0U);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_SPEED], 0U);
  pbl_test_assert_eq(s_card.fn0[CCCR_SPEED], SPEED_SHS);
}

PBL_TEST(sdio, attach_caps_the_clock) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 20000000U), 0);
  pbl_test_assert_eq(card.clock_hz, 20000000U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 20000000U);
  pbl_test_assert_eq(s_card.fn0[CCCR_SPEED], SPEED_SHS);

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 25000000U), 0);
  pbl_test_assert_eq(card.clock_hz, 25000000U);
  pbl_test_assert_eq(s_card.fn0[CCCR_SPEED], SPEED_SHS);

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 40000000U), 0);
  pbl_test_assert_eq(card.clock_hz, 40000000U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 40000000U);
  pbl_test_assert_eq(s_card.fn0[CCCR_SPEED], SPEED_SHS | SPEED_EHS);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
}

PBL_TEST(sdio, card_without_high_speed) {
  struct pbl_sdio_card card;

  s_card.fn0[CCCR_SPEED] = 0U;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.clock_hz, 25000000U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 25000000U);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_SPEED], 0U);
}

PBL_TEST(sdio, low_speed_card) {
  struct pbl_sdio_card card;

  s_card.fn0[CCCR_CAPS] |= CAPS_LSC;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.clock_hz, 400000U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 400000U);
  pbl_test_assert_eq(s_host.ios.bus_width, 1U);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_BUS_IF], 0U);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_SPEED], 0U);

  s_card.fn0[CCCR_CAPS] |= CAPS_4BLS;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.clock_hz, 400000U);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
  pbl_test_assert_eq(s_card.fn0[CCCR_BUS_IF], BUS_IF_CD_OFF | BUS_IF_4BIT);
}

PBL_TEST(sdio, no_card) {
  struct pbl_sdio_card card;

  s_card.present = false;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ENODEV);
  pbl_test_assert_eq(s_host.probes, 1U);
  pbl_test_assert_eq(s_host.count[3], 1U);
  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert_eq(s_host.ios.clock_hz, 0U);
}

PBL_TEST(sdio, card_without_io) {
  struct pbl_sdio_card card;

  s_card.num_funcs = 0U;
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ENODEV);
  pbl_test_assert_eq(s_host.count[3], 0U);
  pbl_test_assert_eq(s_host.ios.power, false);

  s_card.num_funcs = NUM_FUNCS;
  s_card.ocr = 0x00000080U;
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ENODEV);
  pbl_test_assert_eq(s_host.count[3], 0U);
  pbl_test_assert_eq(s_host.probes, 2U);
  pbl_test_assert_eq(s_host.ios.power, false);
}

PBL_TEST(sdio, card_never_ready_tried_at_every_clock) {
  struct pbl_sdio_card card;

  s_card.busy_polls = UINT32_MAX;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ETIMEDOUT);
  pbl_test_assert_eq(s_host.probes, 4U);
  pbl_test_assert_eq(s_host.probe_hz[0], 400000U);
  pbl_test_assert_eq(s_host.probe_hz[1], 300000U);
  pbl_test_assert_eq(s_host.probe_hz[2], 200000U);
  pbl_test_assert_eq(s_host.probe_hz[3], 100000U);
  pbl_test_assert_gt(s_now_ms, 4000U);
  pbl_test_assert_eq(s_host.count[3], 0U);
  pbl_test_assert_eq(s_host.ios.power, false);
}

PBL_TEST(sdio, failed_identification_retried_at_a_slower_clock) {
  struct pbl_sdio_card card;

  prv_fail(3U, 0U, -EIO);

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(s_host.probes, 2U);
  pbl_test_assert_eq(s_host.probe_hz[1], 300000U);
  pbl_test_assert_eq(card.vendor, VENDOR);
  pbl_test_assert_eq(card.clock_hz, 50000000U);
}

PBL_TEST(sdio, attach_needs_a_ready_host) {
  struct pbl_sdio_card card;

  s_wide_device_state = (struct pbl_device_state){0};

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ENODEV);
  pbl_test_assert_eq(s_host.requests, 0U);
  pbl_test_assert_eq(s_host.ios_calls, 0U);
}

PBL_TEST(sdio, attach_fails_when_the_host_cannot_power_the_card) {
  struct pbl_sdio_card card;

  s_host.ios_ret = -EIO;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -EIO);
  pbl_test_assert_eq(s_host.requests, 0U);
  pbl_test_assert_eq(s_host.ios.power, false);
}

PBL_TEST(sdio, attach_fails_on_bring_up_errors) {
  struct pbl_sdio_card card;

  prv_fail(52U, 1U, -EIO);
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -EIO);
  pbl_test_assert_eq(s_host.count[52], 2U);
  pbl_test_assert_eq(s_host.ios.power, false);

  prv_clear_log();
  prv_fail(52U, 8U, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ETIMEDOUT);
  pbl_test_assert_eq(s_host.count[52], 9U);
  pbl_test_assert_eq(s_host.fail_ret, 0);
  pbl_test_assert_eq(s_host.ios.power, false);

  prv_clear_log();
  prv_r5_error(52U, 0U, R5_ERROR);
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -EIO);
  pbl_test_assert_eq(s_host.count[52], 2U);
  pbl_test_assert_eq(s_host.ios.power, false);

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
}

PBL_TEST(sdio, cis_without_manufacturer) {
  struct pbl_sdio_card card;

  s_card.fn0[CIS_MANFID] = 0x22U;
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.vendor, 0U);
  pbl_test_assert_eq(card.device, 0U);
  pbl_test_assert_eq(card.num_funcs, NUM_FUNCS);

  // A link of 0xff ends the chain as well
  s_card.fn0[CIS_MANFID] = 0x20U;
  s_card.fn0[CIS_ADDR + 2U] = 0xffU;
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.vendor, 0U);
  pbl_test_assert_eq(card.device, 0U);

  // A manufacturer tuple too short to hold both codes is skipped
  s_card.fn0[CIS_ADDR + 2U] = 0x02U;
  s_card.fn0[CIS_MANFID + 1U] = 0x02U;
  s_card.fn0[CIS_MANFID + 4U] = 0xffU;
  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.vendor, 0U);
  pbl_test_assert_eq(card.device, 0U);
}

PBL_TEST(sdio, initialised_card_is_taken_over) {
  struct pbl_sdio_card card;

  prv_leave_initialised();

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);

  pbl_test_assert_eq(s_host.log[0].opcode, 52U);
  pbl_test_assert_eq(s_host.log[1].opcode, 0U);
  pbl_test_assert_eq(s_host.log[2].opcode, 5U);
  pbl_test_assert_eq(s_host.log[3].opcode, 7U);
  pbl_test_assert_eq(s_host.log[3].arg, 0U);
  pbl_test_assert_eq(s_host.log[3].flags, PBL_MMC_RSP_NONE);
  pbl_test_assert_eq(s_host.log[4].opcode, 3U);
  pbl_test_assert_eq(s_host.log[5].opcode, 7U);
  pbl_test_assert_eq(s_host.log[5].arg, (uint32_t)(OLD_RCA + 1U) << 16);
  pbl_test_assert_eq(s_host.count[5], 1U);
  pbl_test_assert_eq(s_card.io_resets, 0U);
  pbl_test_assert_eq(s_card.state, CARD_CMD);

  pbl_test_assert_eq(card.num_funcs, NUM_FUNCS);
  pbl_test_assert_eq(card.vendor, VENDOR);
  pbl_test_assert_eq(card.device, DEVICE);
  pbl_test_assert_eq(card.clock_hz, 50000000U);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
  pbl_test_assert_eq(s_host.ios.clock_hz, 50000000U);
  pbl_test_assert_eq(s_card.fn0[CCCR_BUS_IF], BUS_IF_CD_OFF | BUS_IF_4BIT);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_BUS_IF], 2U);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_SPEED], 0U);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0U);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_READY], 0U);
}

PBL_TEST(sdio, initialised_card_taken_over_by_a_narrow_host) {
  struct pbl_sdio_card card;

  prv_leave_initialised();

  pbl_test_assert_eq(pbl_sdio_attach(&s_narrow, &card, 0U), 0);

  pbl_test_assert_eq(card.num_funcs, NUM_FUNCS);
  pbl_test_assert_eq(card.vendor, VENDOR);
  pbl_test_assert_eq(card.clock_hz, 24000000U);
  pbl_test_assert_eq(s_host.ios.bus_width, 1U);
  pbl_test_assert_eq(s_card.fn0[CCCR_BUS_IF], BUS_IF_CD_OFF);
  pbl_test_assert_eq(s_card.cccr_writes[CCCR_BUS_IF], 1U);
  pbl_test_assert_eq(s_card.fn0[CCCR_SPEED], SPEED_SHS);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0U);
}

PBL_TEST(sdio, initialised_card_that_resets_is_identified) {
  struct pbl_sdio_card card;

  prv_leave_initialised();
  s_card.ignores_reset = false;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);

  pbl_test_assert_eq(s_card.io_resets, 1U);
  pbl_test_assert_eq(s_host.count[5], 4U);
  pbl_test_assert_eq(s_host.count[7], 1U);
  pbl_test_assert_eq(card.num_funcs, NUM_FUNCS);
  pbl_test_assert_eq(card.vendor, VENDOR);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
}

PBL_TEST(sdio, initialised_card_without_functions_is_no_card) {
  struct pbl_sdio_card card;

  prv_leave_initialised();
  prv_fail(52U, 1U, -ETIMEDOUT);

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), -ENODEV);
  pbl_test_assert_eq(s_host.probes, 1U);
  pbl_test_assert_eq(s_host.count[52], 2U);
  pbl_test_assert_eq(s_host.ios.power, false);
}

PBL_TEST(sdio, enable_func_waits_until_ready) {
  struct pbl_sdio_card card;
  uint64_t start;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  s_card.ready_polls = 3U;
  start = s_now_ms;

  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 100U), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0x02U);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_READY], 0x02U);
  pbl_test_assert_eq(s_now_ms - start, 3U);

  s_card.ready_polls = 0U;
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 2U, 0U), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0x06U);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_READY], 0x06U);
  pbl_test_assert_eq(s_now_ms - start, 3U);
}

PBL_TEST(sdio, enable_func_times_out) {
  struct pbl_sdio_card card;
  uint64_t start;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  s_card.never_ready = 0x04U;
  start = s_now_ms;

  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 2U, 50U), -ETIMEDOUT);
  pbl_test_assert_eq(s_now_ms - start, 51U);

  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 50U), 0);
}

PBL_TEST(sdio, enable_func_errors) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  prv_clear_log();

  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 0U, 100U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, NUM_FUNCS + 1U, 100U), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 0U);

  prv_fail(52U, 0U, -EIO);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 100U), -EIO);
  pbl_test_assert_eq(s_host.requests, 1U);

  prv_fail(52U, 1U, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 100U), -ETIMEDOUT);
  pbl_test_assert_eq(s_host.requests, 3U);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0U);

  prv_fail(52U, 2U, -EIO);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 100U), -EIO);
  pbl_test_assert_eq(s_host.requests, 6U);

  prv_r5_error(52U, 0U, R5_ILLEGAL_COMMAND);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 100U), -EIO);
}

PBL_TEST(sdio, disable_func) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 1U, 100U), 0);
  pbl_test_assert_eq(pbl_sdio_enable_func(&card, 2U, 100U), 0);
  prv_clear_log();

  pbl_test_assert_eq(pbl_sdio_disable_func(&card, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_disable_func(&card, NUM_FUNCS + 1U), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 0U);

  pbl_test_assert_eq(pbl_sdio_disable_func(&card, 1U), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0x04U);
  pbl_test_assert_eq(pbl_sdio_disable_func(&card, 2U), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_IO_ENABLE], 0U);

  prv_fail(52U, 1U, -EIO);
  pbl_test_assert_eq(pbl_sdio_disable_func(&card, 1U), -EIO);
}

PBL_TEST(sdio, set_block_size) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  prv_clear_log();

  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 6U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, PBL_SDIO_MAX_FUNCS, 64U), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 0U);

  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 320U), 0);
  pbl_test_assert_eq(s_card.fn0[0x110U], 0x40U);
  pbl_test_assert_eq(s_card.fn0[0x111U], 0x01U);
  pbl_test_assert_eq(s_host.requests, 2U);

  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 2U, 64U), 0);
  pbl_test_assert_eq(s_card.fn0[0x210U], 0x40U);
  pbl_test_assert_eq(s_card.fn0[0x211U], 0x00U);

  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 0U, 32U), 0);
  pbl_test_assert_eq(s_card.fn0[0x010U], 0x20U);
  pbl_test_assert_eq(s_card.fn0[0x011U], 0x00U);

  prv_fail(52U, 0U, -EIO);
  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 64U), -EIO);
  prv_fail(52U, 1U, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 64U), -ETIMEDOUT);
}

PBL_TEST(sdio, failed_block_size_keeps_the_last_one) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);

  prv_fail(52U, 1U, -EIO);
  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 0x120U), -EIO);
  pbl_test_assert_eq(pbl_sdio_set_block_size(&card, 1U, 64U), 0);
  prv_clear_log();

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 128U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 1U);
  assert_xfer(0, RW_BLOCK | RW_INCR | RW_ARG(1U, 0U, 2U), 64U, 2U);
}

PBL_TEST(sdio, func_irq) {
  struct pbl_sdio_card card;

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  prv_clear_log();

  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 0U, true), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, NUM_FUNCS + 1U, true), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, NUM_FUNCS + 1U, false), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 0U);

  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 1U, true), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_INT_ENABLE], 0x03U);
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 2U, true), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_INT_ENABLE], 0x07U);

  // The master enable stays
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 1U, false), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_INT_ENABLE], 0x05U);
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 2U, false), 0);
  pbl_test_assert_eq(s_card.fn0[CCCR_INT_ENABLE], 0x01U);

  prv_fail(52U, 0U, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 1U, true), -ETIMEDOUT);
  prv_fail(52U, 1U, -EIO);
  pbl_test_assert_eq(pbl_sdio_enable_func_irq(&card, 1U, true), -EIO);
  pbl_test_assert_eq(s_card.fn0[CCCR_INT_ENABLE], 0x01U);
}

PBL_TEST(sdio, readb_and_writeb) {
  struct pbl_sdio_card card;
  uint8_t val = 0U;

  prv_attach(&s_wide, &card, 0U);

  pbl_test_assert_eq(pbl_sdio_writeb(&card, 1U, 0x123U, 0xa5U), 0);
  pbl_test_assert_eq(s_card.mem[0][0x123U], 0xa5U);
  pbl_test_assert_eq(s_host.log[0].opcode, 52U);
  pbl_test_assert_eq(s_host.log[0].arg, RW_WRITE | RW_ARG(1U, 0x123U, 0xa5U));
  pbl_test_assert_eq(s_host.log[0].flags, PBL_MMC_RSP_R1);

  pbl_test_assert_eq(pbl_sdio_readb(&card, 1U, 0x123U, &val), 0);
  pbl_test_assert_eq(val, 0xa5U);
  pbl_test_assert_eq(s_host.log[1].opcode, 52U);
  pbl_test_assert_eq(s_host.log[1].arg, RW_ARG(1U, 0x123U, 0U));

  s_card.mem[0][FN_SIZE - 1U] = 0x3cU;
  pbl_test_assert_eq(pbl_sdio_readb(&card, 1U, FN_SIZE - 1U, &val), 0);
  pbl_test_assert_eq(val, 0x3cU);

  pbl_test_assert_eq(pbl_sdio_readb(&card, 0U, CCCR_CAPS, &val), 0);
  pbl_test_assert_eq(val, CAPS_SMB);
  pbl_test_assert_eq(pbl_sdio_readb(&card, 0U, CIS_MANFID + 2U, &val), 0);
  pbl_test_assert_eq(val, (uint8_t)VENDOR);
  pbl_test_assert_eq(s_host.requests, 5U);

  pbl_test_assert_eq(pbl_sdio_readb(&card, PBL_SDIO_MAX_FUNCS, 0U, &val), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_writeb(&card, PBL_SDIO_MAX_FUNCS, 0U, 0U), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 5U);
}

PBL_TEST(sdio, transfers_reject_bad_requests) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 0U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 6U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_read(&card, PBL_SDIO_MAX_FUNCS, 0U, s_buf, 4U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_buf, 0U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_buf, 6U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_write(&card, PBL_SDIO_MAX_FUNCS, 0U, s_buf, 4U, 0U), -EINVAL);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, &s_buf[1], 4U, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, &s_buf[1], 4U, 0U), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 0U);
}

PBL_TEST(sdio, short_transfers_use_byte_mode) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);
  prv_fill(s_ref, 64U, 1U);

  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0x100U, s_ref, 64U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 1U);
  assert_xfer(0, RW_WRITE | RW_INCR | RW_ARG(1U, 0x100U, 64U), 64U, 1U);
  pbl_test_assert_mem_eq(&s_card.mem[0][0x100U], s_ref, 64U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0x120U, s_buf, 32U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 2U);
  assert_xfer(1, RW_INCR | RW_ARG(1U, 0x120U, 32U), 32U, 1U);
  pbl_test_assert_mem_eq(s_buf, &s_ref[32], 32U);
  pbl_test_assert_eq(s_host.count[52], 0U);
}

PBL_TEST(sdio, long_transfers_use_block_mode) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);
  prv_fill(s_ref, 256U, 2U);

  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0x200U, s_ref, 256U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 1U);
  assert_xfer(0, RW_WRITE | RW_BLOCK | RW_INCR | RW_ARG(1U, 0x200U, 4U), 64U, 4U);
  pbl_test_assert_mem_eq(&s_card.mem[0][0x200U], s_ref, 256U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0x200U, s_buf, 256U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 2U);
  assert_xfer(1, RW_BLOCK | RW_INCR | RW_ARG(1U, 0x200U, 4U), 64U, 4U);
  pbl_test_assert_mem_eq(s_buf, s_ref, 256U);
}

PBL_TEST(sdio, rest_of_a_block_transfer_uses_byte_mode) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);
  prv_fill(&s_card.mem[0][0x80U], 212U, 3U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0x80U, s_buf, 212U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 2U);
  assert_xfer(0, RW_BLOCK | RW_INCR | RW_ARG(1U, 0x80U, 3U), 64U, 3U);
  assert_xfer(1, RW_INCR | RW_ARG(1U, 0x80U + 192U, 20U), 20U, 1U);
  pbl_test_assert_mem_eq(s_buf, &s_card.mem[0][0x80U], 212U);
}

PBL_TEST(sdio, transfers_split_by_the_blocks_of_the_host) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);
  prv_fill(s_ref, 1280U, 4U);

  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_ref, 1280U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 3U);
  assert_xfer(0, RW_WRITE | RW_BLOCK | RW_INCR | RW_ARG(1U, 0U, 8U), 64U, 8U);
  assert_xfer(1, RW_WRITE | RW_BLOCK | RW_INCR | RW_ARG(1U, 512U, 8U), 64U, 8U);
  assert_xfer(2, RW_WRITE | RW_BLOCK | RW_INCR | RW_ARG(1U, 1024U, 4U), 64U, 4U);
  pbl_test_assert_mem_eq(s_card.mem[0], s_ref, 1280U);
}

PBL_TEST(sdio, transfers_split_by_the_block_count_of_a_command) {
  struct pbl_sdio_card card;

  prv_attach(&s_narrow, &card, 8U);
  prv_fill(s_ref, 4800U, 5U);

  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_ref, 4800U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 2U);
  assert_xfer(0, RW_WRITE | RW_BLOCK | RW_INCR | RW_ARG(1U, 0U, 511U), 8U, 511U);
  assert_xfer(1, RW_WRITE | RW_BLOCK | RW_INCR | RW_ARG(1U, 4088U, 89U), 8U, 89U);
  pbl_test_assert_mem_eq(s_card.mem[0], s_ref, 4800U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 4800U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 4U);
  pbl_test_assert_mem_eq(s_buf, s_ref, 4800U);
}

PBL_TEST(sdio, transfers_without_a_block_size_use_byte_mode) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 0U);
  prv_fill(s_card.mem[0], 1100U, 6U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 1100U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 3U);
  assert_xfer(0, RW_INCR | RW_ARG(1U, 0U, 0U), 512U, 1U);
  assert_xfer(1, RW_INCR | RW_ARG(1U, 512U, 0U), 512U, 1U);
  assert_xfer(2, RW_INCR | RW_ARG(1U, 1024U, 76U), 76U, 1U);
  pbl_test_assert_mem_eq(s_buf, s_card.mem[0], 1100U);
}

PBL_TEST(sdio, card_without_block_mode) {
  struct pbl_sdio_card card;

  s_card.fn0[CCCR_CAPS] &= (uint8_t)~CAPS_SMB;
  prv_attach(&s_wide, &card, 64U);
  prv_fill(s_ref, 256U, 7U);

  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0x40U, s_ref, 256U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 4U);
  for (uint32_t i = 0U; i < 4U; i++) {
    assert_xfer(i, RW_WRITE | RW_INCR | RW_ARG(1U, 0x40U + i * 64U, 64U), 64U, 1U);
  }
  pbl_test_assert_mem_eq(&s_card.mem[0][0x40U], s_ref, 256U);
}

PBL_TEST(sdio, blocks_longer_than_a_byte_mode_transfer) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 1024U);
  prv_fill(s_card.mem[0], 2048U, 8U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 768U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 2U);
  assert_xfer(0, RW_INCR | RW_ARG(1U, 0U, 0U), 512U, 1U);
  assert_xfer(1, RW_INCR | RW_ARG(1U, 512U, 256U), 256U, 1U);
  pbl_test_assert_mem_eq(s_buf, s_card.mem[0], 768U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 2048U, PBL_SDIO_INCR), 0);
  pbl_test_assert_eq(s_host.num_xfers, 3U);
  assert_xfer(2, RW_BLOCK | RW_INCR | RW_ARG(1U, 0U, 2U), 1024U, 2U);
  pbl_test_assert_mem_eq(s_buf, s_card.mem[0], 2048U);
}

PBL_TEST(sdio, transfers_at_a_fixed_address) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);
  prv_fill(s_ref, 852U, 9U);

  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0x40U, s_ref, 852U, 0U), 0);
  pbl_test_assert_eq(s_host.num_xfers, 3U);
  assert_xfer(0, RW_WRITE | RW_BLOCK | RW_ARG(1U, 0x40U, 8U), 64U, 8U);
  assert_xfer(1, RW_WRITE | RW_BLOCK | RW_ARG(1U, 0x40U, 5U), 64U, 5U);
  assert_xfer(2, RW_WRITE | RW_ARG(1U, 0x40U, 20U), 20U, 1U);
  pbl_test_assert_eq(s_card.fifo_wr[0], 852U);
  pbl_test_assert_mem_eq(s_card.fifo[0], s_ref, 852U);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0x40U, s_buf, 852U, 0U), 0);
  pbl_test_assert_eq(s_host.num_xfers, 6U);
  assert_xfer(3, RW_BLOCK | RW_ARG(1U, 0x40U, 8U), 64U, 8U);
  assert_xfer(4, RW_BLOCK | RW_ARG(1U, 0x40U, 5U), 64U, 5U);
  assert_xfer(5, RW_ARG(1U, 0x40U, 20U), 20U, 1U);
  pbl_test_assert_mem_eq(s_buf, s_ref, 852U);
}

PBL_TEST(sdio, host_errors_end_a_transfer) {
  struct pbl_sdio_card card;
  uint8_t val;

  prv_attach(&s_wide, &card, 64U);

  prv_fail(53U, 1U, -EIO);
  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_ref, 1280U, PBL_SDIO_INCR), -EIO);
  pbl_test_assert_eq(s_host.count[53], 2U);

  prv_fail(53U, 0U, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 1280U, PBL_SDIO_INCR), -ETIMEDOUT);
  pbl_test_assert_eq(s_host.count[53], 3U);

  prv_fail(52U, 0U, -ETIMEDOUT);
  pbl_test_assert_eq(pbl_sdio_readb(&card, 1U, 0U, &val), -ETIMEDOUT);
  prv_fail(52U, 0U, -EIO);
  pbl_test_assert_eq(pbl_sdio_writeb(&card, 1U, 0U, 1U), -EIO);

  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 1280U, PBL_SDIO_INCR), 0);
}

PBL_TEST(sdio, card_errors_fail_with_eio) {
  static const uint32_t errors[] = {
    R5_OUT_OF_RANGE, R5_FUNCTION_NUMBER, R5_ERROR, R5_ILLEGAL_COMMAND, R5_COM_CRC_ERROR,
  };
  struct pbl_sdio_card card;
  uint8_t val;

  prv_attach(&s_wide, &card, 64U);

  for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(errors); i++) {
    prv_r5_error(52U, 0U, errors[i]);
    pbl_test_assert_eq(pbl_sdio_readb(&card, 1U, 0U, &val), -EIO);
    prv_r5_error(52U, 0U, errors[i]);
    pbl_test_assert_eq(pbl_sdio_writeb(&card, 1U, 0U, 1U), -EIO);
    prv_r5_error(53U, 0U, errors[i]);
    pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 64U, PBL_SDIO_INCR), -EIO);
    prv_r5_error(53U, 0U, errors[i]);
    pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_buf, 256U, PBL_SDIO_INCR), -EIO);
  }

  prv_clear_log();
  prv_r5_error(53U, 1U, R5_ERROR);
  pbl_test_assert_eq(pbl_sdio_write(&card, 1U, 0U, s_ref, 1280U, PBL_SDIO_INCR), -EIO);
  pbl_test_assert_eq(s_host.num_xfers, 2U);

  // Function 2 is not enabled, and the card has no function 3
  pbl_test_assert_eq(pbl_sdio_readb(&card, 2U, 0U, &val), -EIO);
  pbl_test_assert_eq(pbl_sdio_read(&card, 2U, 0U, s_buf, 64U, PBL_SDIO_INCR), -EIO);
  pbl_test_assert_eq(pbl_sdio_writeb(&card, 3U, 0U, 1U), -EIO);

  pbl_test_assert_eq(pbl_sdio_readb(&card, 1U, FN_SIZE, &val), -EIO);
  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, FN_SIZE - 4U, s_buf, 8U, PBL_SDIO_INCR), -EIO);

  pbl_test_assert_eq(pbl_sdio_readb(&card, 1U, 0U, &val), 0);
  pbl_test_assert_eq(pbl_sdio_read(&card, 1U, 0U, s_buf, 256U, PBL_SDIO_INCR), 0);
}

PBL_TEST(sdio, detach_powers_the_card_off) {
  struct pbl_sdio_card card;

  prv_attach(&s_wide, &card, 64U);
  pbl_test_assert_eq(pbl_mmc_sdio_irq_enable(&s_wide, prv_irq_handler, nullptr), 0);
  pbl_test_assert_eq(s_host.irq_enabled, true);
  pbl_mmc_sdio_irq(&s_wide);
  pbl_test_assert_eq(s_host.irqs, 1U);

  pbl_sdio_detach(&card);

  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert_eq(s_host.ios.clock_hz, 0U);
  pbl_test_assert_eq(s_host.ios.bus_width, 1U);
  pbl_test_assert_eq(s_host.irq_enabled, false);
  pbl_mmc_sdio_irq(&s_wide);
  pbl_test_assert_eq(s_host.irqs, 1U);
  pbl_test_assert_eq(s_host.requests, 0U);

  pbl_test_assert_eq(pbl_sdio_attach(&s_wide, &card, 0U), 0);
  pbl_test_assert_eq(card.vendor, VENDOR);
}

PBL_TEST(sdio, detach_from_a_host_without_card_interrupt) {
  struct pbl_sdio_card card;

  prv_attach(&s_narrow, &card, 0U);

  pbl_sdio_detach(&card);

  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert_eq(s_host.ios.clock_hz, 0U);
  pbl_test_assert_eq(s_host.requests, 0U);
}

PBL_TEST(sdio, detach_leaves_a_host_that_is_not_ready) {
  struct pbl_sdio_card card;
  uint32_t ios_calls;

  prv_attach(&s_wide, &card, 0U);
  ios_calls = s_host.ios_calls;
  s_wide_device_state = (struct pbl_device_state){0};

  pbl_sdio_detach(&card);

  pbl_test_assert_eq(s_host.ios_calls, ios_calls);
  pbl_test_assert_eq(s_host.ios.power, true);
}
