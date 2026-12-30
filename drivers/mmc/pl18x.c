/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "pl18x_regs.h"

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mmc/pl18x.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

PBL_LOG_MODULE_DEFINE(driver_mmc_pl18x, CONFIG_DRIVER_MMC_LOG_LEVEL);

#define CLKDIV_MAX PBL_FIELD_GET(STM32_CLOCK_CLKDIV_MASK, UINT32_MAX)

// Command and busy timeout, in card clock cycles: 100 ms, and at least a second at the
// identification clock
#define CMD_TIMEOUT_CYCLES_MIN 400000U
#define CMD_TIMEOUT_DIV        10U
// Data timeout, in command timeouts
#define DATA_TIMEOUT_MUL 5U

// Waiting for the interrupt, past the longest timeout the controller counts
#define REQUEST_TIMEOUT_MS 6000U

#define STA_ERRORS                                                                     \
  (STM32_STA_CCRCFAIL | STM32_STA_DCRCFAIL | STM32_STA_CTIMEOUT | STM32_STA_DTIMEOUT | \
   STM32_STA_TXUNDERR | STM32_STA_RXOVERR | STM32_STA_IDMATE)

static const struct pbl_mmc_pl18x *prv_mmci(const struct pbl_mmc_host *host) {
  return PBL_CONTAINER_OF(host, const struct pbl_mmc_pl18x, host);
}

static inline uint32_t prv_read(const struct pbl_mmc_pl18x *mmci, uint32_t offset) {
  return pbl_readl(mmci->base + offset);
}

static inline void prv_write(const struct pbl_mmc_pl18x *mmci, uint32_t offset, uint32_t val) {
  pbl_writel(val, mmci->base + offset);
}

static uint32_t prv_cmd_timeout(const struct pbl_mmc_pl18x *mmci) {
  return PBL_MAX(mmci->state->clock_hz / CMD_TIMEOUT_DIV, CMD_TIMEOUT_CYCLES_MIN);
}

// Unpowered, which also stops the card clock
static void prv_hw_setup(const struct pbl_mmc_pl18x *mmci) {
  prv_write(mmci, MMCI_POWER_OFFSET, STM32_POWER_PWRCTRL_OFF);
  prv_write(mmci, MMCI_MASK0_OFFSET, 0U);
  prv_write(mmci, MMCI_CLEAR_OFFSET, STM32_STA_ALL);
  prv_write(mmci, MMCI_DCTRL_OFFSET, 0U);
  prv_write(mmci, STM32_IDMACTRL_OFFSET, 0U);
}

static int prv_init(const struct pbl_mmc_host *host) {
  const struct pbl_mmc_pl18x *mmci = prv_mmci(host);
  int ret;

  if (mmci->periphid != PBL_MMC_PL18X_PERIPHID_STM32_SDMMC) {
    return -ENOTSUP;
  }

  ret = pbl_clk_enable(&mmci->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_reset(&mmci->rst);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&mmci->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  prv_hw_setup(mmci);

  pbl_irq_enable(mmci->irq);

  return 0;
}

// The card clock is the kernel clock divided by twice CLKDIV, or the kernel clock with CLKDIV 0
static int prv_calc_clock(const struct pbl_mmc_pl18x *mmci, uint32_t clock_hz, uint32_t *div,
                          uint32_t *actual_hz) {
  uint64_t rate_mhz;
  uint32_t rate_hz;
  int ret;

  ret = pbl_clk_get_rate(&mmci->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  if (clock_hz >= rate_hz) {
    *div = 0U;
    *actual_hz = rate_hz;
    return 0;
  }

  *div = PBL_MIN(PBL_DIV_ROUND_UP(rate_hz, 2U * clock_hz), CLKDIV_MAX);
  *actual_hz = rate_hz / (2U * *div);

  return 0;
}

static int prv_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  const struct pbl_mmc_pl18x *mmci = prv_mmci(host);
  struct pbl_mmc_pl18x_state *state = mmci->state;
  uint32_t div = 0U, actual_hz = 0U, widbus;
  int ret;

  if (ios->clock_hz != 0U) {
    ret = prv_calc_clock(mmci, ios->clock_hz, &div, &actual_hz);
    if (ret != 0) {
      return ret;
    }
  }

  switch (ios->bus_width) {
    case 4U:
      widbus = STM32_CLOCK_WIDBUS_4;
      break;
    case 8U:
      widbus = STM32_CLOCK_WIDBUS_8;
      break;
    default:
      widbus = STM32_CLOCK_WIDBUS_1;
      break;
  }

  state->clkcr = PBL_FIELD_PREP(STM32_CLOCK_CLKDIV_MASK, div) |
                 PBL_FIELD_PREP(STM32_CLOCK_WIDBUS_MASK, widbus);
  state->clock_hz = actual_hz;

  // The clock runs while the lines are driven, and a divider of 0 bypasses it. Once powered on,
  // the controller only leaves that state through a reset.
  if (!ios->power || actual_hz == 0U) {
    if (PBL_FIELD_GET(STM32_POWER_PWRCTRL_MASK, prv_read(mmci, MMCI_POWER_OFFSET)) ==
        STM32_POWER_PWRCTRL_ON) {
      ret = pbl_reset_reset(&mmci->rst);
      if (ret != 0) {
        return ret;
      }
      prv_hw_setup(mmci);
    }
    prv_write(mmci, MMCI_CLOCK_OFFSET, state->clkcr);
  } else {
    prv_write(mmci, MMCI_CLOCK_OFFSET, state->clkcr);
    prv_write(mmci, MMCI_POWER_OFFSET, STM32_POWER_PWRCTRL_ON);
  }

  PBL_LOG_DBG("%s: card clock %lu Hz", host->dev.name, (unsigned long)actual_hz);

  return 0;
}

// Bring the controller back after a request it did not end, keeping the card's settings
static void prv_recover(const struct pbl_mmc_pl18x *mmci) {
  uint32_t power = prv_read(mmci, MMCI_POWER_OFFSET);

  (void)pbl_reset_reset(&mmci->rst);
  prv_hw_setup(mmci);
  prv_write(mmci, MMCI_POWER_OFFSET, power);
  prv_write(mmci, MMCI_CLOCK_OFFSET, mmci->state->clkcr);
}

static int prv_status_to_errno(uint32_t status) {
  if ((status & (STM32_STA_CTIMEOUT | STM32_STA_DTIMEOUT)) != 0U) {
    return -ETIMEDOUT;
  }

  if ((status & (STM32_STA_CCRCFAIL | STM32_STA_DCRCFAIL)) != 0U) {
    return -EILSEQ;
  }

  if ((status & (STM32_STA_TXUNDERR | STM32_STA_RXOVERR | STM32_STA_IDMATE)) != 0U) {
    return -EIO;
  }

  return 0;
}

// The response registers hold bits 127 to 1 of a long response, the CRC in the low byte
static void prv_read_resp(const struct pbl_mmc_pl18x *mmci, struct pbl_mmc_cmd *cmd) {
  if ((cmd->flags & PBL_MMC_RSP_136) == 0U) {
    cmd->resp[0] = prv_read(mmci, MMCI_RESP0_OFFSET);
    return;
  }

  for (uint32_t i = 0U; i < 4U; i++) {
    cmd->resp[i] = prv_read(mmci, MMCI_RESP0_OFFSET + (i * 4U));
  }
  cmd->resp[3] &= ~0xffU;
}

static int prv_start_data(const struct pbl_mmc_pl18x *mmci, const struct pbl_mmc_data *data) {
  const uint32_t len = data->blksz * data->blocks;
  uint32_t dctrl;

  if (data->blksz == 0U || (data->blksz & (data->blksz - 1U)) != 0U || len > STM32_DLEN_MASK) {
    return -EINVAL;
  }

  dctrl = PBL_FIELD_PREP(STM32_DCTRL_DBLOCKSIZE_MASK, PBL_CTZ(data->blksz));
  if (!data->write) {
    dctrl |= STM32_DCTRL_DTDIR;
    pbl_dcache_invalidate_range(data->buf, len);
  } else {
    pbl_dcache_flush_range(data->buf, len);
  }

  // The data path starts once the card has answered the command
  prv_write(mmci, MMCI_DTIMER_OFFSET, prv_cmd_timeout(mmci) * DATA_TIMEOUT_MUL);
  prv_write(mmci, MMCI_DLEN_OFFSET, len);
  prv_write(mmci, MMCI_DCTRL_OFFSET, dctrl);
  prv_write(mmci, STM32_IDMABASE0_OFFSET, (uint32_t)(uintptr_t)data->buf);
  prv_write(mmci, STM32_IDMACTRL_OFFSET, STM32_IDMACTRL_IDMAEN);

  return 0;
}

static int prv_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                       const struct pbl_mmc_data *data) {
  const struct pbl_mmc_pl18x *mmci = prv_mmci(host);
  struct pbl_mmc_pl18x_state *state = mmci->state;
  uint32_t mask = STA_ERRORS, reg;
  int ret;

  if (state->clock_hz == 0U) {
    return -EIO;
  }

  pbl_sem_reset(&state->done);
  state->data = data;
  state->status = 0U;
  state->busy = data == nullptr && (cmd->flags & PBL_MMC_RSP_BUSY) != 0U;

  prv_write(mmci, MMCI_CLEAR_OFFSET, STM32_STA_ALL);

  reg = PBL_FIELD_PREP(STM32_CMD_CMDINDEX_MASK, cmd->opcode) | STM32_CMD_CPSMEN;
  if ((cmd->flags & PBL_MMC_RSP_136) != 0U) {
    reg |= PBL_FIELD_PREP(STM32_CMD_WAITRESP_MASK, STM32_CMD_WAITRESP_LONG);
  } else if ((cmd->flags & PBL_MMC_RSP_CRC) != 0U) {
    reg |= PBL_FIELD_PREP(STM32_CMD_WAITRESP_MASK, STM32_CMD_WAITRESP_SHORT);
  } else if ((cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) {
    reg |= PBL_FIELD_PREP(STM32_CMD_WAITRESP_MASK, STM32_CMD_WAITRESP_SHORT_NOCRC);
  }

  if (data != nullptr) {
    ret = prv_start_data(mmci, data);
    if (ret != 0) {
      return ret;
    }
    reg |= STM32_CMD_CMDTRANS;
    mask |= STM32_STA_DATAEND;
  } else {
    // The busy signal after an R1b response counts against the data timer, and lasts as long as
    // a write
    prv_write(
        mmci, MMCI_DTIMER_OFFSET,
        prv_cmd_timeout(mmci) * (((cmd->flags & PBL_MMC_RSP_BUSY) != 0U) ? DATA_TIMEOUT_MUL : 1U));
    mask |= ((cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) ? STM32_STA_CMDREND : STM32_STA_CMDSENT;
  }

  // Stop transmission also stops the data path
  if (cmd->opcode == 12U) {
    reg |= STM32_CMD_CMDSTOP;
  }

  prv_write(mmci, MMCI_ARG_OFFSET, cmd->arg);
  prv_write(mmci, MMCI_MASK0_OFFSET, mask);
  prv_write(mmci, MMCI_CMD_OFFSET, reg);

  ret = pbl_sem_take(&state->done, PBL_MSEC(REQUEST_TIMEOUT_MS));
  if (ret != 0) {
    prv_write(mmci, MMCI_MASK0_OFFSET, 0U);
    ret = -ETIMEDOUT;
  } else {
    ret = prv_status_to_errno(state->status);
  }

  if (ret == 0 && (cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) {
    prv_read_resp(mmci, cmd);
    if ((cmd->flags & PBL_MMC_RSP_OPCODE) != 0U &&
        PBL_FIELD_GET(STM32_RESPCMD_MASK, prv_read(mmci, MMCI_RESPCMD_OFFSET)) != cmd->opcode) {
      ret = -EILSEQ;
    }
  }

  if (data != nullptr) {
    prv_write(mmci, STM32_IDMACTRL_OFFSET, 0U);
    prv_write(mmci, MMCI_DCTRL_OFFSET, 0U);
    if (ret == 0 && !data->write) {
      pbl_dcache_invalidate_range(data->buf, data->blksz * data->blocks);
    }
  }

  prv_write(mmci, MMCI_CMD_OFFSET, 0U);

  // A data path left running, or a request the controller never ended
  if ((prv_read(mmci, MMCI_STATUS_OFFSET) & STM32_STA_DPSMACT) != 0U ||
      (ret == -ETIMEDOUT && (state->status & (STM32_STA_CTIMEOUT | STM32_STA_DTIMEOUT)) == 0U)) {
    PBL_LOG_WRN("%s: CMD%u stuck, resetting the controller", host->dev.name, cmd->opcode);
    prv_recover(mmci);
  }

  return ret;
}

void pbl_mmc_pl18x_irq_handler(const struct pbl_mmc_pl18x *mmci) {
  struct pbl_mmc_pl18x_state *state = mmci->state;
  const uint32_t mask = prv_read(mmci, MMCI_MASK0_OFFSET);
  const uint32_t status = prv_read(mmci, MMCI_STATUS_OFFSET);
  const uint32_t pending = status & mask;
  bool complete = false;

  prv_write(mmci, MMCI_CLEAR_OFFSET, pending);
  state->status |= pending;

  if ((pending & STA_ERRORS) != 0U) {
    complete = true;
  } else if ((pending & (STM32_STA_DATAEND | STM32_STA_CMDSENT | STM32_STA_BUSYD0END)) != 0U) {
    complete = true;
  } else if ((pending & STM32_STA_CMDREND) != 0U) {
    // An R1b response ends once the card releases D0
    if (state->busy && (status & STM32_STA_BUSYD0) != 0U) {
      prv_write(mmci, MMCI_MASK0_OFFSET, STA_ERRORS | STM32_STA_BUSYD0END);
    } else {
      complete = true;
    }
  }

  if (complete) {
    prv_write(mmci, MMCI_MASK0_OFFSET, 0U);
    pbl_sem_give(&state->done);
  }
}

const struct pbl_mmc_host_ops pbl_mmc_pl18x_ops = {
  .init = prv_init,
  .set_ios = prv_set_ios,
  .request = prv_request,
};

#include PBL_DT_INSTANCES(arm_pl18x_mmc)
