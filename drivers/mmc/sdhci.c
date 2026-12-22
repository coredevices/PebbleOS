/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sdhci_regs.h"

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mmc/sdhci.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

PBL_LOG_MODULE_DEFINE(driver_mmc_sdhci, CONFIG_DRIVER_MMC_LOG_LEVEL);

// The card clock is the base clock over twice the divider
#define CLK_DIV_MIN 1U
#define CLK_DIV_MAX 1023U

#define BLKSZ_MAX 2048U

// The DMA stops at each multiple of this address until it is given the next one
#define SDMA_BOUNDARY 0x80000U

// Fastest card clock of the default speed mode
#define DEFAULT_SPEED_MAX_HZ 25000000U

#define RESET_TIMEOUT_US      100000U
#define CLK_STABLE_TIMEOUT_US 20000U
#define INHIBIT_TIMEOUT_US    10000U
// The controller times out by itself, unless its clock is stopped or it is stuck
#define REQUEST_TIMEOUT_MS 6000U

#define INT_CMD_ERRORS  (SDHCI_INT_TIMEOUT | SDHCI_INT_CRC | SDHCI_INT_END_BIT | SDHCI_INT_INDEX)
#define INT_DATA_ERRORS (SDHCI_INT_DATA_TIMEOUT | SDHCI_INT_DATA_CRC | SDHCI_INT_DATA_END_BIT)
#define INT_ERRORS      (INT_CMD_ERRORS | INT_DATA_ERRORS)
#define INT_ALL         (INT_ERRORS | SDHCI_INT_RESPONSE | SDHCI_INT_DATA_END | SDHCI_INT_DMA_END)

static const struct pbl_mmc_sdhci *prv_sdhci(const struct pbl_mmc_host *host) {
  return PBL_CONTAINER_OF(host, const struct pbl_mmc_sdhci, host);
}

static int prv_reset(const struct pbl_mmc_sdhci *sdhci, uint8_t mask) {
  int ret;

  pbl_writeb(mask, sdhci->base + SDHCI_RESET_OFFSET);
  ret = PBL_POLL_BUSY_US((pbl_readb(sdhci->base + SDHCI_RESET_OFFSET) & mask) == 0U, 1U,
                         RESET_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("%s: reset timed out", sdhci->host.dev.name);
    return ret;
  }

  if (sdhci->variant == PBL_MMC_SDHCI_SF32LB58) {
    pbl_writel(SF32LB58_SDHCI_BURST_INCR_ALL, sdhci->base + SF32LB58_SDHCI_BURST_OFFSET);
    pbl_writew(SF32LB58_SDHCI_HOST_CONTROL2_SDR, sdhci->base + SDHCI_HOST_CONTROL2_OFFSET);
    pbl_writeb(SF32LB58_SDHCI_CLK_TUNE_SDR, sdhci->base + SF32LB58_SDHCI_CLK_TUNE_OFFSET);
  }

  return 0;
}

static int prv_hw_setup(const struct pbl_mmc_sdhci *sdhci) {
  int ret;

  ret = prv_reset(sdhci, SDHCI_RESET_ALL);
  if (ret != 0) {
    return ret;
  }

  pbl_writel(0U, sdhci->base + SDHCI_SIGNAL_ENABLE_OFFSET);
  pbl_writel(INT_ALL, sdhci->base + SDHCI_INT_ENABLE_OFFSET);
  pbl_writeb(SDHCI_TIMEOUT_MAX, sdhci->base + SDHCI_TIMEOUT_OFFSET);

  return 0;
}

static int prv_apply_clock(const struct pbl_mmc_sdhci *sdhci, uint32_t clock_hz) {
  uint64_t rate_mhz;
  uint32_t rate_hz;
  uint32_t div;
  uint16_t reg;
  int ret;

  pbl_writew(0U, sdhci->base + SDHCI_CLOCK_CONTROL_OFFSET);
  if (clock_hz == 0U) {
    return 0;
  }

  ret = pbl_clk_get_rate(&sdhci->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  div = PBL_CLAMP(PBL_DIV_ROUND_UP(rate_hz, 2U * clock_hz), CLK_DIV_MIN, CLK_DIV_MAX);

  reg = PBL_FIELD_PREP(SDHCI_CLOCK_CONTROL_DIV_MASK, div & 0xffU) |
        PBL_FIELD_PREP(SDHCI_CLOCK_CONTROL_DIV_HI_MASK, div >> 8) | SDHCI_CLOCK_CONTROL_INT_EN;
  pbl_writew(reg, sdhci->base + SDHCI_CLOCK_CONTROL_OFFSET);

  ret = PBL_POLL_BUSY_US(
      (pbl_readw(sdhci->base + SDHCI_CLOCK_CONTROL_OFFSET) & SDHCI_CLOCK_CONTROL_INT_STABLE) != 0U,
      1U, CLK_STABLE_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("%s: clock not stable", sdhci->host.dev.name);
    return ret;
  }

  pbl_writew(reg | SDHCI_CLOCK_CONTROL_CARD_EN, sdhci->base + SDHCI_CLOCK_CONTROL_OFFSET);

  PBL_LOG_DBG("%s: card clock %lu Hz", sdhci->host.dev.name, (unsigned long)(rate_hz / (2U * div)));

  return 0;
}

static int prv_apply_ios(const struct pbl_mmc_sdhci *sdhci, const struct pbl_mmc_ios *ios) {
  uint8_t power = 0U;
  uint8_t ctrl = 0U;

  if (ios->power) {
    power = (sdhci->variant == PBL_MMC_SDHCI_SF32LB58)
                ? SF32LB58_SDHCI_POWER_CONTROL_PP
                : (SDHCI_POWER_CONTROL_330 | SDHCI_POWER_CONTROL_ON);
  }
  pbl_writeb(power, sdhci->base + SDHCI_POWER_CONTROL_OFFSET);

  if (ios->bus_width == 4U) {
    ctrl |= SDHCI_HOST_CONTROL_4BIT;
  } else if (ios->bus_width == 8U) {
    ctrl |= SDHCI_HOST_CONTROL_8BIT;
  }
  // The SF32LB58 tunes its clock instead
  if (sdhci->variant != PBL_MMC_SDHCI_SF32LB58 && ios->clock_hz > DEFAULT_SPEED_MAX_HZ) {
    ctrl |= SDHCI_HOST_CONTROL_HISPD;
  }
  pbl_writeb(ctrl, sdhci->base + SDHCI_HOST_CONTROL_OFFSET);

  return prv_apply_clock(sdhci, ios->clock_hz);
}

static int prv_init(const struct pbl_mmc_host *host) {
  const struct pbl_mmc_sdhci *sdhci = prv_sdhci(host);
  uint32_t version;
  int ret;

  ret = pbl_clk_enable(&sdhci->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_reset(&sdhci->rst);
  if (ret != 0) {
    return ret;
  }

  version = PBL_FIELD_GET(SDHCI_HOST_VERSION_SPEC_MASK,
                          pbl_readw(sdhci->base + SDHCI_HOST_VERSION_OFFSET));
  if (version < SDHCI_HOST_VERSION_SPEC_300) {
    PBL_LOG_ERR("%s: version %lu not supported", host->dev.name, (unsigned long)version);
    return -ENOTSUP;
  }

  ret = prv_hw_setup(sdhci);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&sdhci->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_enable(sdhci->irq);

  return 0;
}

static int prv_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  const struct pbl_mmc_sdhci *sdhci = prv_sdhci(host);
  int ret;

  ret = prv_apply_ios(sdhci, ios);
  if (ret != 0) {
    return ret;
  }

  sdhci->state->ios = *ios;

  return 0;
}

static int prv_status_to_errno(uint32_t status) {
  // The end of the transfer takes precedence over its timeout
  if ((status & SDHCI_INT_DATA_END) != 0U) {
    status &= ~SDHCI_INT_DATA_TIMEOUT;
  }

  if ((status & (SDHCI_INT_TIMEOUT | SDHCI_INT_DATA_TIMEOUT)) != 0U) {
    return -ETIMEDOUT;
  }

  return ((status & INT_ERRORS) != 0U) ? -EILSEQ : 0;
}

// The controller gives 136-bit responses from their low word up, without the CRC byte
static void prv_read_resp(const struct pbl_mmc_sdhci *sdhci, struct pbl_mmc_cmd *cmd) {
  uint32_t raw[4];

  for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(raw); i++) {
    raw[i] = pbl_readl(sdhci->base + SDHCI_RESPONSE_OFFSET + i * 4U);
  }

  if ((cmd->flags & PBL_MMC_RSP_136) == 0U) {
    cmd->resp[0] = raw[0];
    return;
  }

  cmd->resp[0] = (raw[3] << 8) | (raw[2] >> 24);
  cmd->resp[1] = (raw[2] << 8) | (raw[1] >> 24);
  cmd->resp[2] = (raw[1] << 8) | (raw[0] >> 24);
  cmd->resp[3] = raw[0] << 8;
}

static void prv_setup_data(const struct pbl_mmc_sdhci *sdhci, const struct pbl_mmc_data *data) {
  uint32_t len = data->blksz * data->blocks;
  uint16_t mode = SDHCI_TRANSFER_MODE_DMA | SDHCI_TRANSFER_MODE_BLK_COUNT_EN;

  if (data->write) {
    pbl_dcache_flush_range(data->buf, len);
  } else {
    pbl_dcache_invalidate_range(data->buf, len);
    mode |= SDHCI_TRANSFER_MODE_READ;
  }
  if (data->blocks > 1U) {
    mode |= SDHCI_TRANSFER_MODE_MULTI;
  }

  sdhci->state->dma_addr = (uint32_t)(uintptr_t)data->buf;
  pbl_writel(sdhci->state->dma_addr, sdhci->base + SDHCI_DMA_ADDRESS_OFFSET);
  pbl_writew(
      PBL_FIELD_PREP(SDHCI_BLOCK_SIZE_SDMA_BOUNDARY_MASK, SDHCI_BLOCK_SIZE_SDMA_BOUNDARY_512K) |
          PBL_FIELD_PREP(SDHCI_BLOCK_SIZE_SIZE_MASK, data->blksz),
      sdhci->base + SDHCI_BLOCK_SIZE_OFFSET);
  pbl_writew((uint16_t)data->blocks, sdhci->base + SDHCI_BLOCK_COUNT_OFFSET);
  pbl_writew(mode, sdhci->base + SDHCI_TRANSFER_MODE_OFFSET);
}

static uint16_t prv_command(const struct pbl_mmc_cmd *cmd, const struct pbl_mmc_data *data) {
  uint16_t reg = PBL_FIELD_PREP(SDHCI_COMMAND_INDEX_MASK, cmd->opcode);

  // The end of a busy signal is not waited for, so R1b is as R1 to the controller
  if ((cmd->flags & PBL_MMC_RSP_136) != 0U) {
    reg |= PBL_FIELD_PREP(SDHCI_COMMAND_RESP_MASK, SDHCI_COMMAND_RESP_LONG);
  } else if ((cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) {
    reg |= PBL_FIELD_PREP(SDHCI_COMMAND_RESP_MASK, SDHCI_COMMAND_RESP_SHORT);
  }
  if ((cmd->flags & PBL_MMC_RSP_CRC) != 0U) {
    reg |= SDHCI_COMMAND_CRC_CHK;
  }
  if ((cmd->flags & PBL_MMC_RSP_OPCODE) != 0U) {
    reg |= SDHCI_COMMAND_INDEX_CHK;
  }
  if (data != nullptr) {
    reg |= SDHCI_COMMAND_DATA;
  }

  return reg;
}

// Free the command and data lines after an error, or reset a controller that is stuck
static void prv_recover(const struct pbl_mmc_sdhci *sdhci, bool stuck) {
  if (!stuck && prv_reset(sdhci, SDHCI_RESET_CMD | SDHCI_RESET_DATA) == 0) {
    return;
  }

  PBL_LOG_WRN("%s: stuck, resetting the controller", sdhci->host.dev.name);
  (void)pbl_reset_reset(&sdhci->rst);
  if (prv_hw_setup(sdhci) == 0) {
    (void)prv_apply_ios(sdhci, &sdhci->state->ios);
  }
}

static int prv_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                       const struct pbl_mmc_data *data) {
  const struct pbl_mmc_sdhci *sdhci = prv_sdhci(host);
  struct pbl_mmc_sdhci_state *state = sdhci->state;
  uint32_t inhibit = SDHCI_PRESENT_STATE_CMD_INHIBIT;
  int ret;

  if (state->ios.clock_hz == 0U) {
    return -EIO;
  }

  if (data != nullptr) {
    if (data->blksz > BLKSZ_MAX) {
      return -EINVAL;
    }
    inhibit |= SDHCI_PRESENT_STATE_DATA_INHIBIT;
  }

  ret = PBL_POLL_BUSY_US((pbl_readl(sdhci->base + SDHCI_PRESENT_STATE_OFFSET) & inhibit) == 0U, 1U,
                         INHIBIT_TIMEOUT_US);
  if (ret != 0) {
    prv_recover(sdhci, true);
    return -EIO;
  }

  pbl_sem_reset(&state->done);
  state->data = data;
  state->status = 0U;

  if (data != nullptr) {
    prv_setup_data(sdhci, data);
  } else {
    pbl_writew(0U, sdhci->base + SDHCI_TRANSFER_MODE_OFFSET);
  }

  pbl_writel(INT_ALL, sdhci->base + SDHCI_INT_STATUS_OFFSET);
  pbl_writel(INT_ALL, sdhci->base + SDHCI_SIGNAL_ENABLE_OFFSET);
  pbl_writel(cmd->arg, sdhci->base + SDHCI_ARGUMENT_OFFSET);
  pbl_writew(prv_command(cmd, data), sdhci->base + SDHCI_COMMAND_OFFSET);

  ret = pbl_sem_take(&state->done, PBL_MSEC(REQUEST_TIMEOUT_MS));
  if (ret != 0) {
    pbl_writel(0U, sdhci->base + SDHCI_SIGNAL_ENABLE_OFFSET);
    prv_recover(sdhci, true);
    return -ETIMEDOUT;
  }

  ret = prv_status_to_errno(state->status);
  if (ret != 0) {
    prv_recover(sdhci, false);
    return ret;
  }

  if ((cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) {
    prv_read_resp(sdhci, cmd);
  }

  if (data != nullptr && !data->write) {
    pbl_dcache_invalidate_range(data->buf, data->blksz * data->blocks);
  }

  return 0;
}

void pbl_mmc_sdhci_irq_handler(const struct pbl_mmc_sdhci *sdhci) {
  struct pbl_mmc_sdhci_state *state = sdhci->state;
  uint32_t end = (state->data != nullptr) ? SDHCI_INT_DATA_END : SDHCI_INT_RESPONSE;
  uint32_t pending = pbl_readl(sdhci->base + SDHCI_INT_STATUS_OFFSET) & INT_ALL;

  pbl_writel(pending, sdhci->base + SDHCI_INT_STATUS_OFFSET);
  state->status |= pending;

  if ((pending & (INT_ERRORS | end)) != 0U) {
    pbl_writel(0U, sdhci->base + SDHCI_SIGNAL_ENABLE_OFFSET);
    pbl_sem_give(&state->done);
    return;
  }

  if ((pending & SDHCI_INT_DMA_END) != 0U) {
    state->dma_addr = (state->dma_addr & ~(SDMA_BOUNDARY - 1U)) + SDMA_BOUNDARY;
    pbl_writel(state->dma_addr, sdhci->base + SDHCI_DMA_ADDRESS_OFFSET);
  }
}

const struct pbl_mmc_host_ops pbl_mmc_sdhci_ops = {
  .init = prv_init,
  .set_ios = prv_set_ios,
  .request = prv_request,
};

#include PBL_DT_INSTANCES(sifli_sf32lb58_sdhci_mmc)
