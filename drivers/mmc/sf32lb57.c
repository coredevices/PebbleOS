/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mmc/sf32lb57.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <hardware/sf32lb57_sdmmc.h>

PBL_LOG_MODULE_DEFINE(driver_mmc_sf32lb57, CONFIG_DRIVER_MMC_LOG_LEVEL);

#define CLK_DIV_MIN 2U
#define CLK_DIV_MAX (PBL_FIELD_GET(SDMMC_CLKCR_DIV_MASK, UINT32_MAX) + 1U)

#define MAX_DATA_LEN (PBL_FIELD_GET(SDMMC_DLR_DATA_LEN_MASK, UINT32_MAX) + 1U)

// Response timeout, in card clock cycles: 10 ms, far past the 64 cycles a card answers within, so
// that looking for a card in an empty slot takes little
#define CMD_TIMEOUT_DIV 100U
// Data timeout, in card clock cycles: 500 ms, and at least 5 s at the identification clock
#define DATA_TIMEOUT_CYCLES_MIN 2000000U
#define DATA_TIMEOUT_DIV        2U

// Waiting for the interrupt, past the longest timeout the controller counts
#define REQUEST_TIMEOUT_MS 6000U
// Waiting for the DMA channel to drain once the controller is done
#define DMA_TIMEOUT_MS 100U
// Waiting for the data path to go idle
#define DATA_IDLE_TIMEOUT_US 10000U

// The start bit error is not one: a card interrupt on DAT1 raises it
#define SR_ERRORS                                                                            \
  (SDMMC_SR_CMD_RSP_CRC | SDMMC_SR_CMD_TIMEOUT | SDMMC_SR_DATA_CRC | SDMMC_SR_DATA_TIMEOUT | \
   SDMMC_SR_FIFO_UNDERRUN | SDMMC_SR_FIFO_OVERRUN)
// Status of a request: the card interrupt is not one
#define SR_REQUEST (SDMMC_SR_ALL & ~SDMMC_SR_SDIO)
#define SDIO_IRQ_DETECT \
  (SDMMC_CEATA_ENABLE_SDIO_IRQ | SDMMC_CEATA_SDIO_4WIRES_IRQ | SDMMC_CEATA_SDIO_4WIRES_MULTI_IRQ)

static const struct pbl_mmc_sf32lb57 *prv_sdmmc(const struct pbl_mmc_host *host) {
  return PBL_CONTAINER_OF(host, const struct pbl_mmc_sf32lb57, host);
}

static inline uint32_t prv_getreg(const struct pbl_mmc_sf32lb57 *sdmmc, uint32_t offset) {
  return pbl_readl(sdmmc->base + offset);
}

static inline void prv_putreg(const struct pbl_mmc_sf32lb57 *sdmmc, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, sdmmc->base + offset);
}

// The request interrupts, next to the card interrupt while it is unmasked
static void prv_set_ier(const struct pbl_mmc_sf32lb57 *sdmmc, uint32_t request) {
  pbl_modifyl(SR_REQUEST, request, sdmmc->base + SF32LB57_SDMMC_IER_OFFSET);
}

// The detection restarts when it is enabled again, which catches a card still asking
static void prv_sdio_irq_mask(const struct pbl_mmc_sf32lb57 *sdmmc) {
  sdmmc->state->sdio_irq = false;
  pbl_modifyl(SDMMC_SR_SDIO, 0U, sdmmc->base + SF32LB57_SDMMC_IER_OFFSET);
}

static void prv_sdio_irq_arm(const struct pbl_mmc_sf32lb57 *sdmmc) {
  pbl_modifyl(0U, SDIO_IRQ_DETECT, sdmmc->base + SF32LB57_SDMMC_CEATA_OFFSET);
  pbl_modifyl(0U, SDMMC_SR_SDIO, sdmmc->base + SF32LB57_SDMMC_IER_OFFSET);
}

static uint32_t prv_cmd_timeout(const struct pbl_mmc_sf32lb57 *sdmmc) {
  return sdmmc->state->clock_hz / CMD_TIMEOUT_DIV;
}

static uint32_t prv_data_timeout(const struct pbl_mmc_sf32lb57 *sdmmc) {
  return PBL_MAX(sdmmc->state->clock_hz / DATA_TIMEOUT_DIV, DATA_TIMEOUT_CYCLES_MIN);
}

static int prv_apply_clock(const struct pbl_mmc_sf32lb57 *sdmmc, uint32_t clock_hz) {
  uint64_t rate_mhz;
  uint32_t rate_hz;
  uint32_t div;
  int ret;

  if (clock_hz == 0U) {
    pbl_modifyl(0U, SDMMC_CLKCR_STOP_CLK, sdmmc->base + SF32LB57_SDMMC_CLKCR_OFFSET);
    sdmmc->state->clock_hz = 0U;
    return 0;
  }

  ret = pbl_clk_get_rate(&sdmmc->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  div = PBL_CLAMP(PBL_DIV_ROUND_UP(rate_hz, clock_hz), CLK_DIV_MIN, CLK_DIV_MAX);

  pbl_modifyl(SDMMC_CLKCR_DIV_MASK | SDMMC_CLKCR_STOP_CLK,
              PBL_FIELD_PREP(SDMMC_CLKCR_DIV_MASK, div - 1U),
              sdmmc->base + SF32LB57_SDMMC_CLKCR_OFFSET);
  sdmmc->state->clock_hz = rate_hz / div;

  PBL_LOG_DBG("%s: card clock %lu Hz", sdmmc->host.dev.name, (unsigned long)sdmmc->state->clock_hz);

  return 0;
}

// Card unpowered and its clock stopped
static void prv_hw_setup(const struct pbl_mmc_sf32lb57 *sdmmc) {
  prv_putreg(sdmmc, SF32LB57_SDMMC_IER_OFFSET, 0U);
  prv_putreg(sdmmc, SF32LB57_SDMMC_DCR_OFFSET, PBL_FIELD_PREP(SDMMC_DCR_BLOCK_SIZE_MASK, 511U));
  pbl_modifyl(0U, SDMMC_CLKCR_VOID_FIFO_ERROR | SDMMC_CLKCR_STOP_CLK,
              sdmmc->base + SF32LB57_SDMMC_CLKCR_OFFSET);
  pbl_modifyl(SDMMC_CDR_ITIMING_SEL, 0U, sdmmc->base + SF32LB57_SDMMC_CDR_OFFSET);
  prv_putreg(sdmmc, SF32LB57_SDMMC_SR_OFFSET, SDMMC_SR_ALL);
  pbl_modifyl(SDMMC_PCR_PWR_MASK, 0U, sdmmc->base + SF32LB57_SDMMC_PCR_OFFSET);
}

static void prv_dma_done(void *arg, int status) {
  const struct pbl_mmc_sf32lb57 *sdmmc = arg;

  sdmmc->state->dma_status = status;
  pbl_sem_give(&sdmmc->state->dma_done);
}

static int prv_init(const struct pbl_mmc_host *host) {
  const struct pbl_mmc_sf32lb57 *sdmmc = prv_sdmmc(host);
  const struct pbl_dma_slave_config cfg = {
    .src_addr = sdmmc->base + SF32LB57_SDMMC_FIFO_OFFSET,
    .dst_addr = sdmmc->base + SF32LB57_SDMMC_FIFO_OFFSET,
    .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_4_BYTES,
    .dst_addr_width = PBL_DMA_SLAVE_BUSWIDTH_4_BYTES,
  };
  int ret;

  ret = pbl_clk_enable(&sdmmc->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_reset(&sdmmc->rst);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_dma_slave_config(sdmmc->dma, &cfg);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&sdmmc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  prv_hw_setup(sdmmc);
  sdmmc->state->bus_width = 1U;

  pbl_irq_enable(sdmmc->irq);

  return 0;
}

static int prv_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  const struct pbl_mmc_sf32lb57 *sdmmc = prv_sdmmc(host);
  int ret;

  ret = prv_apply_clock(sdmmc, ios->clock_hz);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(SDMMC_PCR_PWR_MASK,
              PBL_FIELD_PREP(SDMMC_PCR_PWR_MASK, ios->power ? SDMMC_PCR_PWR_ON : 0U),
              sdmmc->base + SF32LB57_SDMMC_PCR_OFFSET);
  sdmmc->state->bus_width = ios->bus_width;

  return 0;
}

// Bring the controller back after a request it did not end, keeping the card's settings
static void prv_recover(const struct pbl_mmc_sf32lb57 *sdmmc) {
  uint32_t clkcr = prv_getreg(sdmmc, SF32LB57_SDMMC_CLKCR_OFFSET);
  uint32_t pcr = prv_getreg(sdmmc, SF32LB57_SDMMC_PCR_OFFSET);
  uint32_t ceata = prv_getreg(sdmmc, SF32LB57_SDMMC_CEATA_OFFSET);
  uint32_t ier = prv_getreg(sdmmc, SF32LB57_SDMMC_IER_OFFSET) & SDMMC_SR_SDIO;

  (void)pbl_reset_reset(&sdmmc->rst);
  prv_hw_setup(sdmmc);
  prv_putreg(sdmmc, SF32LB57_SDMMC_CLKCR_OFFSET, clkcr);
  prv_putreg(sdmmc, SF32LB57_SDMMC_PCR_OFFSET, pcr);
  prv_putreg(sdmmc, SF32LB57_SDMMC_CEATA_OFFSET, ceata);
  prv_putreg(sdmmc, SF32LB57_SDMMC_IER_OFFSET, ier);
}

static int prv_status_to_errno(uint32_t status, uint32_t flags) {
  if ((status & (SDMMC_SR_CMD_TIMEOUT | SDMMC_SR_DATA_TIMEOUT)) != 0U) {
    return -ETIMEDOUT;
  }

  if ((status & SDMMC_SR_DATA_CRC) != 0U ||
      ((status & SDMMC_SR_CMD_RSP_CRC) != 0U && (flags & PBL_MMC_RSP_CRC) != 0U)) {
    return -EILSEQ;
  }

  if ((status & (SDMMC_SR_FIFO_UNDERRUN | SDMMC_SR_FIFO_OVERRUN)) != 0U) {
    return -EIO;
  }

  return 0;
}

// The controller gives 136-bit responses from their low word up, without the CRC byte
static void prv_read_resp(const struct pbl_mmc_sf32lb57 *sdmmc, struct pbl_mmc_cmd *cmd) {
  uint32_t raw[4];

  for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(raw); i++) {
    raw[i] = prv_getreg(sdmmc, SF32LB57_SDMMC_RAR1_OFFSET + i * 4U);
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

static int prv_start_data(const struct pbl_mmc_sf32lb57 *sdmmc, const struct pbl_mmc_data *data) {
  uint32_t len = data->blksz * data->blocks;
  uint32_t wire;
  uint32_t dcr;

  if (len > MAX_DATA_LEN) {
    return -EINVAL;
  }

  switch (sdmmc->state->bus_width) {
    case 4U:
      wire = SDMMC_DCR_WIRE_MODE_4;
      break;
    case 8U:
      wire = SDMMC_DCR_WIRE_MODE_8;
      break;
    default:
      wire = SDMMC_DCR_WIRE_MODE_1;
      break;
  }

  dcr = SDMMC_DCR_TRAN_DATA_EN | PBL_FIELD_PREP(SDMMC_DCR_WIRE_MODE_MASK, wire) |
        PBL_FIELD_PREP(SDMMC_DCR_BLOCK_SIZE_MASK, data->blksz - 1U);
  if (!data->write) {
    dcr |= SDMMC_DCR_R_WN;
  }

  prv_putreg(sdmmc, SF32LB57_SDMMC_DCR_OFFSET, 0U);
  prv_putreg(sdmmc, SF32LB57_SDMMC_TOR_OFFSET, prv_data_timeout(sdmmc));
  prv_putreg(sdmmc, SF32LB57_SDMMC_DLR_OFFSET, PBL_FIELD_PREP(SDMMC_DLR_DATA_LEN_MASK, len - 1U));
  prv_putreg(sdmmc, SF32LB57_SDMMC_DCR_OFFSET, dcr);

  if (data->write) {
    pbl_dcache_flush_range(data->buf, len);
    // The data path starts once the card has answered the command
    return pbl_dma_prep_slave_single(sdmmc->dma, data->buf, len, PBL_DMA_MEM_TO_DEV, prv_dma_done,
                                     (void *)sdmmc);
  }

  pbl_dcache_invalidate_range(data->buf, len);
  prv_putreg(sdmmc, SF32LB57_SDMMC_DCR_OFFSET, dcr | SDMMC_DCR_DATA_START);

  return pbl_dma_prep_slave_single(sdmmc->dma, data->buf, len, PBL_DMA_DEV_TO_MEM, prv_dma_done,
                                   (void *)sdmmc);
}

static int prv_finish_data(const struct pbl_mmc_sf32lb57 *sdmmc, const struct pbl_mmc_data *data) {
  int ret;

  ret = pbl_sem_take(&sdmmc->state->dma_done, PBL_MSEC(DMA_TIMEOUT_MS));
  if (ret != 0) {
    return -ETIMEDOUT;
  }

  if (sdmmc->state->dma_status != 0) {
    return sdmmc->state->dma_status;
  }

  if (!data->write) {
    pbl_dcache_invalidate_range(data->buf, data->blksz * data->blocks);
  }

  return PBL_POLL_BUSY_US((prv_getreg(sdmmc, SF32LB57_SDMMC_SR_OFFSET) & SDMMC_SR_DATA_BUSY) == 0U,
                          1U, DATA_IDLE_TIMEOUT_US);
}

static int prv_request_locked(const struct pbl_mmc_sf32lb57 *sdmmc, struct pbl_mmc_cmd *cmd,
                              const struct pbl_mmc_data *data) {
  struct pbl_mmc_sf32lb57_state *state = sdmmc->state;
  // CMD_SENT raises no interrupt, CMD_DONE also ends commands without a response
  uint32_t ier = SR_ERRORS | SDMMC_SR_CMD_DONE;
  uint32_t ccr;
  int ret;

  if (state->clock_hz == 0U) {
    return -EIO;
  }

  pbl_sem_reset(&state->done);
  pbl_sem_reset(&state->dma_done);
  state->data = data;
  state->status = 0U;
  state->dma_status = 0;

  if (data != nullptr) {
    ret = prv_start_data(sdmmc, data);
    if (ret != 0) {
      prv_putreg(sdmmc, SF32LB57_SDMMC_DCR_OFFSET, 0U);
      return ret;
    }
    ier |= SDMMC_SR_DATA_DONE;
  } else {
    prv_putreg(sdmmc, SF32LB57_SDMMC_TOR_OFFSET, prv_cmd_timeout(sdmmc));
  }

  ccr = PBL_FIELD_PREP(SDMMC_CCR_CMD_INDEX_MASK, cmd->opcode) | SDMMC_CCR_CMD_TX_EN |
        SDMMC_CCR_CMD_START;
  if ((cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) {
    ccr |= SDMMC_CCR_CMD_HAS_RSP;
  }
  if ((cmd->flags & PBL_MMC_RSP_136) != 0U) {
    ccr |= SDMMC_CCR_CMD_LONG_RSP;
  }
  if ((cmd->flags & PBL_MMC_RSP_CRC) == 0U) {
    ier &= ~SDMMC_SR_CMD_RSP_CRC;
  }

  // Writing IER interrupts for the status already set, as the CRC error of an R3 response
  prv_putreg(sdmmc, SF32LB57_SDMMC_SR_OFFSET, SR_REQUEST);
  prv_putreg(sdmmc, SF32LB57_SDMMC_CAR_OFFSET, cmd->arg);
  prv_set_ier(sdmmc, ier);
  prv_putreg(sdmmc, SF32LB57_SDMMC_CCR_OFFSET, ccr);

  ret = pbl_sem_take(&state->done, PBL_MSEC(REQUEST_TIMEOUT_MS));
  if (ret != 0) {
    prv_set_ier(sdmmc, 0U);
    ret = -ETIMEDOUT;
  } else {
    ret = prv_status_to_errno(state->status, cmd->flags);
  }

  if (ret == 0 && (cmd->flags & PBL_MMC_RSP_PRESENT) != 0U) {
    prv_read_resp(sdmmc, cmd);
    if ((cmd->flags & PBL_MMC_RSP_OPCODE) != 0U &&
        PBL_FIELD_GET(SDMMC_RIR_RSP_INDEX_MASK, prv_getreg(sdmmc, SF32LB57_SDMMC_RIR_OFFSET)) !=
            cmd->opcode) {
      ret = -EILSEQ;
    }
  }

  if (data != nullptr) {
    if (ret == 0) {
      ret = prv_finish_data(sdmmc, data);
    }
    if (ret != 0) {
      (void)pbl_dma_terminate(sdmmc->dma);
      prv_putreg(sdmmc, SF32LB57_SDMMC_DCR_OFFSET, 0U);
    }

    // A transfer on the data lines stops the detection of the card interrupt
    pbl_irq_lock();
    if (state->sdio_irq) {
      prv_sdio_irq_arm(sdmmc);
    }
    pbl_irq_unlock();
  }

  if (ret == -ETIMEDOUT && (state->status & (SDMMC_SR_CMD_TIMEOUT | SDMMC_SR_DATA_TIMEOUT)) == 0U) {
    PBL_LOG_WRN("%s: CMD%u stuck, resetting the controller", sdmmc->host.dev.name, cmd->opcode);
    prv_recover(sdmmc);
  }

  return ret;
}

static int prv_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                       const struct pbl_mmc_data *data) {
  const struct pbl_mmc_sf32lb57 *sdmmc = prv_sdmmc(host);
  int ret;

  pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPSLEEP);
  ret = prv_request_locked(sdmmc, cmd, data);
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPSLEEP);

  return ret;
}

void pbl_mmc_sf32lb57_irq_handler(const struct pbl_mmc_sf32lb57 *sdmmc) {
  struct pbl_mmc_sf32lb57_state *state = sdmmc->state;
  const struct pbl_mmc_data *data = state->data;
  uint32_t ier = prv_getreg(sdmmc, SF32LB57_SDMMC_IER_OFFSET);
  uint32_t pending = prv_getreg(sdmmc, SF32LB57_SDMMC_SR_OFFSET) & ier;
  bool complete;

  prv_putreg(sdmmc, SF32LB57_SDMMC_SR_OFFSET, pending);
  state->status |= pending & SR_REQUEST;

  if ((pending & SR_REQUEST) == 0U) {
    complete = false;
  } else if ((pending & SR_ERRORS) != 0U) {
    complete = true;
  } else if (data == nullptr) {
    complete = (pending & SDMMC_SR_CMD_DONE) != 0U;
  } else {
    if (data->write && (pending & SDMMC_SR_CMD_DONE) != 0U) {
      pbl_modifyl(0U, SDMMC_DCR_DATA_START, sdmmc->base + SF32LB57_SDMMC_DCR_OFFSET);
    }
    complete = (pending & SDMMC_SR_DATA_DONE) != 0U;
  }

  if (complete) {
    prv_set_ier(sdmmc, 0U);
    pbl_sem_give(&state->done);
  }

  if ((pending & SDMMC_SR_SDIO) != 0U) {
    prv_sdio_irq_mask(sdmmc);
    pbl_mmc_sdio_irq(&sdmmc->host);
  }
}

static void prv_sdio_irq_enable(const struct pbl_mmc_host *host, bool enable) {
  const struct pbl_mmc_sf32lb57 *sdmmc = prv_sdmmc(host);

  if (enable) {
    sdmmc->state->sdio_irq = true;
    prv_sdio_irq_arm(sdmmc);
  } else {
    prv_sdio_irq_mask(sdmmc);
  }
}

const struct pbl_mmc_host_ops pbl_mmc_sf32lb57_ops = {
  .init = prv_init,
  .set_ios = prv_set_ios,
  .request = prv_request,
  .sdio_irq_enable = prv_sdio_irq_enable,
};

#include PBL_DT_INSTANCES(sifli_sf32lb57_sdmmc_mmc)
