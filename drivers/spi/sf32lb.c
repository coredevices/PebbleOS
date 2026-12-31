/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/sf32lb.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#ifdef CONFIG_SOC_SF32LB57
#include <hardware/sf32lb57_spi.h>

#define FIFO_CTRL_OFFSET SF32LB57_SPI_FIFO_CTRL_OFFSET
#define INTE_OFFSET      SF32LB57_SPI_INTE_OFFSET
#define STATUS_OFFSET    SF32LB57_SPI_STATUS_OFFSET
#define DATA_OFFSET      SF32LB57_SPI_DATA_OFFSET
// The clock settings are part of the control register
#define CLK_CTRL_EN     SPI_TOP_CTRL_CLK_SSP_EN
#define CLK_CTRL_DIV    SPI_TOP_CTRL_CLK_DIV_MASK
#define TOP_CTRL_OFFSET SF32LB57_SPI_TOP_CTRL_OFFSET
#else
#include <hardware/sf32lb52_spi.h>

#define FIFO_CTRL_OFFSET SF32LB52_SPI_FIFO_CTRL_OFFSET
#define INTE_OFFSET      SF32LB52_SPI_INTE_OFFSET
#define STATUS_OFFSET    SF32LB52_SPI_STATUS_OFFSET
#define DATA_OFFSET      SF32LB52_SPI_DATA_OFFSET
#define CLK_CTRL_OFFSET  SF32LB52_SPI_CLK_CTRL_OFFSET
#define CLK_CTRL_EN      SPI_CLK_CTRL_CLK_SSP_EN
#define CLK_CTRL_DIV     SPI_CLK_CTRL_CLK_DIV_MASK
#define TOP_CTRL_OFFSET  SF32LB52_SPI_TOP_CTRL_OFFSET
#endif

#define CLK_DIV_MIN 2U
#define CLK_DIV_MAX PBL_FIELD_GET(CLK_CTRL_DIV, UINT32_MAX)

// Frames in flight, below the 16-entry receive FIFO
#define PIO_INFLIGHT 8U

// Transmit DMA requests while the FIFO holds this many frames or fewer
#define DMA_TX_THRESHOLD 8U

// Draining the FIFO after the last DMA write, at the slowest clock
#define DRAIN_TIMEOUT_US 2000U

static const struct pbl_spi_sf32lb *prv_spi(const struct pbl_spi_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_spi_sf32lb, bus);
}

static inline uint32_t prv_getreg(const struct pbl_spi_sf32lb *spi, uint32_t offset) {
  return pbl_readl(spi->base + offset);
}

static inline void prv_putreg(const struct pbl_spi_sf32lb *spi, uint32_t offset, uint32_t value) {
  pbl_writel(value, spi->base + offset);
}

// Drop what was received and clear the overrun, which transmit-only transfers leave
static void prv_rx_flush(const struct pbl_spi_sf32lb *spi) {
  while ((prv_getreg(spi, STATUS_OFFSET) & SPI_STATUS_RNE) != 0U) {
    (void)prv_getreg(spi, DATA_OFFSET);
  }

  prv_putreg(spi, STATUS_OFFSET, SPI_STATUS_ROR | SPI_STATUS_TUR);
}

static int prv_init(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_sf32lb *spi = prv_spi(bus);
  int ret;

  if (spi->dma_rx != nullptr) {
    const struct pbl_dma_slave_config cfg = {
      .src_addr = spi->base + DATA_OFFSET,
      .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(spi->dma_rx, &cfg);
    if (ret != 0) {
      return ret;
    }
  }

  if (spi->dma_tx != nullptr) {
    const struct pbl_dma_slave_config cfg = {
      .dst_addr = spi->base + DATA_OFFSET,
      .dst_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(spi->dma_tx, &cfg);
    if (ret != 0) {
      return ret;
    }
  }

  ret = pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_SLEEP);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_enable(spi->irq);

  return 0;
}

static int prv_configure(const struct pbl_spi_bus *bus, const struct pbl_spi_dev *dev) {
  const struct pbl_spi_sf32lb *spi = prv_spi(bus);
  uint64_t rate_mhz;
  uint32_t div;
  uint32_t top;
  int ret;

  if ((dev->mode & PBL_SPI_LSB_FIRST) != 0U || dev->max_hz == 0U) {
    return -ENOTSUP;
  }

  ret = pbl_clk_get_rate(&spi->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  div = PBL_MAX((uint32_t)PBL_DIV_ROUND_UP(rate_mhz / 1000U, dev->max_hz), CLK_DIV_MIN);
  if (div > CLK_DIV_MAX) {
    return -EINVAL;
  }

  top = PBL_FIELD_PREP(SPI_TOP_CTRL_DSS_MASK, 8U - 1U);
  if ((dev->mode & PBL_SPI_CPOL) != 0U) {
    top |= SPI_TOP_CTRL_SPO;
  }
  if ((dev->mode & PBL_SPI_CPHA) != 0U) {
    top |= SPI_TOP_CTRL_SPH;
  }

#ifdef CONFIG_SOC_SF32LB57
  top |= CLK_CTRL_EN | PBL_FIELD_PREP(CLK_CTRL_DIV, div);
#else
  spi->state->clk_ctrl = CLK_CTRL_EN | PBL_FIELD_PREP(CLK_CTRL_DIV, div);
#endif
  spi->state->top_ctrl = top;

  return 0;
}

static void prv_enable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_sf32lb *spi = prv_spi(bus);
  uint32_t top = spi->state->top_ctrl;

  if (pbl_pinctrl_has_state(&spi->pinctrl, PBL_PINCTRL_STATE_SLEEP)) {
    (void)pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  }

  pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPWFI);
  (void)pbl_clk_enable(&spi->clk);

  prv_putreg(spi, INTE_OFFSET, 0U);
  prv_putreg(spi, FIFO_CTRL_OFFSET, 0U);
#ifdef CONFIG_SOC_SF32LB57
  prv_putreg(spi, SF32LB57_SPI_TOP_CTRL2_OFFSET, 0U);
#else
  // The divider only takes with the clock already on, and passing through 0 stalls the controller
  prv_putreg(spi, CLK_CTRL_OFFSET, prv_getreg(spi, CLK_CTRL_OFFSET) | CLK_CTRL_EN);
  prv_putreg(spi, CLK_CTRL_OFFSET, spi->state->clk_ctrl);
  prv_putreg(spi, SF32LB52_SPI_TRIWIRE_CTRL_OFFSET, 0U);
#endif
  prv_putreg(spi, TOP_CTRL_OFFSET, top);

  // The clock takes its idle level once the controller has been enabled
  prv_putreg(spi, TOP_CTRL_OFFSET, top | SPI_TOP_CTRL_SSE);
  prv_putreg(spi, TOP_CTRL_OFFSET, top);
  prv_putreg(spi, TOP_CTRL_OFFSET, top | SPI_TOP_CTRL_SSE);

  prv_rx_flush(spi);
}

static void prv_disable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_sf32lb *spi = prv_spi(bus);

  prv_putreg(spi, INTE_OFFSET, 0U);
  prv_putreg(spi, FIFO_CTRL_OFFSET, 0U);
  prv_putreg(spi, TOP_CTRL_OFFSET, spi->state->top_ctrl);
  pbl_irq_clear_pending(spi->irq);

  (void)pbl_clk_disable(&spi->clk);
  (void)pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_SLEEP);
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);
}

// Move received frames out and queue more, keeping at most PIO_INFLIGHT in flight. Returns true
// once every frame has been received.
static bool prv_pio_service(const struct pbl_spi_sf32lb *spi) {
  struct pbl_spi_sf32lb_state *state = spi->state;
  const struct pbl_spi_xfer *xfer = state->xfer;
  uint8_t *rx = xfer->rx_buf;
  const uint8_t *tx = xfer->tx_buf;

  while ((prv_getreg(spi, STATUS_OFFSET) & SPI_STATUS_RNE) != 0U) {
    uint8_t byte = (uint8_t)prv_getreg(spi, DATA_OFFSET);

    if (state->rx_pos < xfer->len) {
      if (rx != nullptr) {
        rx[state->rx_pos] = byte;
      }
      state->rx_pos++;
    }
  }

  while (state->tx_pos < xfer->len && state->tx_pos - state->rx_pos < PIO_INFLIGHT &&
         (prv_getreg(spi, STATUS_OFFSET) & SPI_STATUS_TNF) != 0U) {
    prv_putreg(spi, DATA_OFFSET, (tx != nullptr) ? tx[state->tx_pos] : 0U);
    state->tx_pos++;
  }

  return state->rx_pos == xfer->len;
}

static void prv_dma_end(const struct pbl_spi_sf32lb *spi) {
  prv_putreg(spi, INTE_OFFSET, 0U);
  pbl_modifyl(SPI_FIFO_CTRL_TSRE | SPI_FIFO_CTRL_RSRE, 0U, spi->base + FIFO_CTRL_OFFSET);
}

static void prv_dma_finish(const struct pbl_spi_sf32lb *spi, int status) {
  prv_rx_flush(spi);

  pbl_irq_clear_pending(spi->irq);
  pbl_irq_enable(spi->irq);

  pbl_spi_bus_complete(&spi->bus, status);
}

static void prv_dma_tx_done(void *arg, int status) {
  const struct pbl_spi_sf32lb *spi = arg;
  int ret;

  prv_dma_end(spi);
  ret = PBL_POLL_BUSY_US((prv_getreg(spi, STATUS_OFFSET) & SPI_STATUS_BSY) == 0U, 1U,
                         DRAIN_TIMEOUT_US);

  prv_dma_finish(spi, (status != 0) ? status : ret);
}

static void prv_dma_rx_done(void *arg, int status) {
  const struct pbl_spi_sf32lb *spi = arg;
  const struct pbl_spi_xfer *xfer = spi->state->xfer;

  if (status == 0 && (prv_getreg(spi, STATUS_OFFSET) & SPI_STATUS_ROR) != 0U) {
    status = -EIO;
  }

  prv_dma_end(spi);
  (void)pbl_dma_terminate(spi->dma_tx);
  pbl_dcache_invalidate_range(xfer->rx_buf, xfer->len);

  prv_dma_finish(spi, status);
}

// The service requests also need the interrupts enabled, and masked
static int prv_start_dma(const struct pbl_spi_sf32lb *spi, const struct pbl_spi_xfer *xfer) {
  const bool rx = xfer->rx_buf != nullptr;
  int ret;

  spi->state->xfer = xfer;
  pbl_dcache_flush_range(xfer->tx_buf, xfer->len);

  pbl_irq_disable(spi->irq);

  if (rx) {
    pbl_dcache_invalidate_range(xfer->rx_buf, xfer->len);
    ret = pbl_dma_prep_slave_single(spi->dma_rx, xfer->rx_buf, xfer->len, PBL_DMA_DEV_TO_MEM,
                                    prv_dma_rx_done, (void *)spi);
    if (ret != 0) {
      pbl_irq_enable(spi->irq);
      return ret;
    }
  }

  prv_putreg(spi, FIFO_CTRL_OFFSET,
             PBL_FIELD_PREP(SPI_FIFO_CTRL_TFT_MASK, DMA_TX_THRESHOLD) | SPI_FIFO_CTRL_TSRE |
                 (rx ? SPI_FIFO_CTRL_RSRE : 0U));
  prv_putreg(spi, INTE_OFFSET,
             SPI_INTE_TIE | SPI_INTE_TIM | SPI_INTE_RIM | (rx ? SPI_INTE_RIE : 0U));

  ret = pbl_dma_prep_slave_single(spi->dma_tx, (void *)xfer->tx_buf, xfer->len, PBL_DMA_MEM_TO_DEV,
                                  rx ? nullptr : prv_dma_tx_done, (void *)spi);
  if (ret != 0) {
    prv_dma_end(spi);
    if (rx) {
      (void)pbl_dma_terminate(spi->dma_rx);
    }
    pbl_irq_enable(spi->irq);
  }

  return ret;
}

static bool prv_can_dma(const struct pbl_spi_sf32lb *spi, const struct pbl_spi_xfer *xfer) {
  if (spi->dma_tx == nullptr || xfer->tx_buf == nullptr || xfer->len < SPI_SF32LB_DMA_MIN_BYTES) {
    return false;
  }

  // Invalidating the cache of a buffer that shares its lines would lose its neighbours
  return xfer->rx_buf == nullptr ||
         (spi->dma_rx != nullptr && ((uintptr_t)xfer->rx_buf % PBL_DCACHE_LINE_SIZE) == 0U &&
          (xfer->len % PBL_DCACHE_LINE_SIZE) == 0U);
}

static int prv_start(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer) {
  const struct pbl_spi_sf32lb *spi = prv_spi(bus);
  struct pbl_spi_sf32lb_state *state = spi->state;

  if (prv_can_dma(spi, xfer)) {
    return prv_start_dma(spi, xfer);
  }

  state->xfer = xfer;
  state->tx_pos = 0U;
  state->rx_pos = 0U;

  // Receive requests while one frame or more is waiting
  prv_putreg(spi, FIFO_CTRL_OFFSET, PBL_FIELD_PREP(SPI_FIFO_CTRL_RFT_MASK, 0U));
  (void)prv_pio_service(spi);
  prv_putreg(spi, INTE_OFFSET, SPI_INTE_RIE);

  return 0;
}

void pbl_spi_sf32lb_irq_handler(const struct pbl_spi_sf32lb *spi) {
  if ((prv_getreg(spi, INTE_OFFSET) & SPI_INTE_RIE) == 0U) {
    return;
  }

  if (!prv_pio_service(spi)) {
    return;
  }

  prv_putreg(spi, INTE_OFFSET, 0U);
  pbl_spi_bus_complete(&spi->bus, 0);
}

const struct pbl_spi_bus_ops pbl_spi_sf32lb_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_spi)
#include PBL_DT_INSTANCES(sifli_sf32lb57_spi)
