/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "pl022_regs.h"

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/pl022.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

// 8-entry TX/RX FIFOs in Arm PL022
#define FIFO_DEPTH    8U
#define DMA_MIN_BYTES 32U
#define CPSR_MIN      2U
#define CPSR_MAX      254U
#define SCR_DIV_MAX   256U

static const struct pbl_spi_pl022 *prv_spi(const struct pbl_spi_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_spi_pl022, bus);
}

static inline uint32_t prv_getreg(const struct pbl_spi_pl022 *spi, uint32_t offset) {
  return pbl_readl(spi->base + offset);
}

static inline void prv_putreg(const struct pbl_spi_pl022 *spi, uint32_t offset, uint32_t value) {
  pbl_writel(value, spi->base + offset);
}

static void prv_rx_flush(const struct pbl_spi_pl022 *spi) {
  while ((prv_getreg(spi, PL022_SSPSR_OFFSET) & PL022_SSPSR_RNE) != 0U) {
    (void)prv_getreg(spi, PL022_SSPDR_OFFSET);
  }

  prv_putreg(spi, PL022_SSPICR_OFFSET, PL022_SSPICR_ALL);
}

static int prv_init(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_pl022 *spi = prv_spi(bus);
  int ret;

  if (spi->rst.ctrl != nullptr) {
    ret = pbl_reset_reset(&spi->rst);
    if (ret != 0) {
      return ret;
    }
  }

  if (spi->pinctrl.states[PBL_PINCTRL_STATE_DEFAULT] != nullptr) {
    ret = pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    if (ret != 0) {
      return ret;
    }
  }

  ret = pbl_clk_enable(&spi->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(spi, PL022_SSPCR1_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPDMACR_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPICR_OFFSET, PL022_SSPICR_ALL);
  (void)pbl_clk_disable(&spi->clk);

  if (spi->dma_tx != nullptr) {
#ifdef CONFIG_DMA
    const struct pbl_dma_slave_config cfg = {
      .dst_addr = spi->base + PL022_SSPDR_OFFSET,
      .dst_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(spi->dma_tx, &cfg);
    if (ret != 0) {
      return ret;
    }
#else
    return -ENOTSUP;
#endif
  }

  pbl_irq_enable(spi->irq);

  return 0;
}

static int prv_configure(const struct pbl_spi_bus *bus, const struct pbl_spi_dev *dev) {
  const struct pbl_spi_pl022 *spi = prv_spi(bus);
  uint64_t rate_millihz;
  uint32_t rate_hz;
  uint32_t target;
  uint32_t best_cpsr = 0U;
  uint32_t best_scr = 0U;
  uint32_t best_prod = UINT32_MAX;
  uint32_t cr0;
  int ret;

  if ((dev->mode & PBL_SPI_LSB_FIRST) != 0U) {
    return -ENOTSUP;
  }

  if (dev->max_hz == 0U) {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(&spi->clk, &rate_millihz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = (uint32_t)(rate_millihz / PBL_MILLIHZ_PER_HZ);
  target = PBL_MAX((uint32_t)PBL_DIV_ROUND_UP(rate_hz, dev->max_hz), CPSR_MIN);

  for (uint32_t cpsr = CPSR_MIN; cpsr <= CPSR_MAX; cpsr += 2U) {
    uint32_t scr_plus_1 = PBL_DIV_ROUND_UP(target, cpsr);
    uint32_t prod;

    if (scr_plus_1 > SCR_DIV_MAX) {
      continue;
    }

    prod = cpsr * scr_plus_1;
    if (prod < best_prod) {
      best_prod = prod;
      best_cpsr = cpsr;
      best_scr = scr_plus_1 - 1U;
      if (prod == target) {
        break;
      }
    }
  }

  if (best_cpsr == 0U) {
    return -EINVAL;
  }

  cr0 = PBL_FIELD_PREP(PL022_SSPCR0_DSS_MASK, PL022_SSPCR0_DSS_8BIT) |
        PBL_FIELD_PREP(PL022_SSPCR0_SCR_MASK, best_scr);
  if ((dev->mode & PBL_SPI_CPOL) != 0U) {
    cr0 |= PL022_SSPCR0_SPO;
  }
  if ((dev->mode & PBL_SPI_CPHA) != 0U) {
    cr0 |= PL022_SSPCR0_SPH;
  }

  spi->state->cr0 = cr0;
  spi->state->cpsr = best_cpsr;

  return 0;
}

static void prv_enable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_pl022 *spi = prv_spi(bus);

  spi->state->dma_draining = false;
  prv_putreg(spi, PL022_SSPCR1_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPCPSR_OFFSET, spi->state->cpsr);
  prv_putreg(spi, PL022_SSPCR0_OFFSET, spi->state->cr0);
  prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPDMACR_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPICR_OFFSET, PL022_SSPICR_ALL);
  prv_putreg(spi, PL022_SSPCR1_OFFSET, PL022_SSPCR1_SSE);

  prv_rx_flush(spi);
}

static void prv_disable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_pl022 *spi = prv_spi(bus);

  spi->state->dma_draining = false;
  prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPDMACR_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPCR1_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPICR_OFFSET, PL022_SSPICR_ALL);
  pbl_irq_clear_pending(spi->irq);
}

static int prv_runtime_resume(const struct pbl_spi_bus *bus) {
  return pbl_clk_enable(&prv_spi(bus)->clk);
}

static int prv_runtime_suspend(const struct pbl_spi_bus *bus) {
  return pbl_clk_disable(&prv_spi(bus)->clk);
}

// Keep at most FIFO_DEPTH bytes in flight so the RX FIFO cannot overrun.
static bool prv_pio_service(const struct pbl_spi_pl022 *spi) {
  struct pbl_spi_pl022_state *state = spi->state;
  const struct pbl_spi_xfer *xfer = state->xfer;
  uint8_t *rx = xfer->rx_buf;
  const uint8_t *tx = xfer->tx_buf;

  while ((prv_getreg(spi, PL022_SSPSR_OFFSET) & PL022_SSPSR_RNE) != 0U) {
    uint8_t byte = (uint8_t)prv_getreg(spi, PL022_SSPDR_OFFSET);

    if (state->rx_pos < xfer->len) {
      if (rx != nullptr) {
        rx[state->rx_pos] = byte;
      }
      state->rx_pos++;
    }
  }

  while (state->tx_pos < xfer->len && state->tx_pos - state->rx_pos < FIFO_DEPTH &&
         (prv_getreg(spi, PL022_SSPSR_OFFSET) & PL022_SSPSR_TNF) != 0U) {
    prv_putreg(spi, PL022_SSPDR_OFFSET, (tx != nullptr) ? tx[state->tx_pos] : 0U);
    state->tx_pos++;
  }

  return state->rx_pos == xfer->len;
}

#ifdef CONFIG_DMA
static void prv_dma_done(void *arg, int status) {
  const struct pbl_spi_pl022 *spi = arg;

  prv_putreg(spi, PL022_SSPDMACR_OFFSET, 0U);
  prv_rx_flush(spi);

  if (status != 0) {
    pbl_spi_bus_complete(&spi->bus, status);
    return;
  }

  if ((prv_getreg(spi, PL022_SSPSR_OFFSET) & (PL022_SSPSR_BSY | PL022_SSPSR_RNE)) == 0U) {
    pbl_spi_bus_complete(&spi->bus, 0);
    return;
  }

  spi->state->dma_draining = true;
  prv_putreg(spi, PL022_SSPIMSC_OFFSET, PL022_SSPINT_RX | PL022_SSPINT_RT);
}

static int prv_start_dma(const struct pbl_spi_pl022 *spi, const struct pbl_spi_xfer *xfer) {
  int ret;

  pbl_dcache_flush_range(xfer->tx_buf, xfer->len);

  prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
  prv_putreg(spi, PL022_SSPDMACR_OFFSET, PL022_SSPDMACR_TXDMAE);

  ret = pbl_dma_prep_slave_single(spi->dma_tx, (void *)xfer->tx_buf, xfer->len, PBL_DMA_MEM_TO_DEV,
                                  prv_dma_done, (void *)spi);
  if (ret != 0) {
    prv_putreg(spi, PL022_SSPDMACR_OFFSET, 0U);
  }

  return ret;
}
#endif

static int prv_start(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer) {
  const struct pbl_spi_pl022 *spi = prv_spi(bus);
  struct pbl_spi_pl022_state *state = spi->state;
  uint32_t imsc = PL022_SSPINT_RX | PL022_SSPINT_RT | PL022_SSPINT_ROR;

#ifdef CONFIG_DMA
  if (spi->dma_tx != nullptr && xfer->tx_buf != nullptr && xfer->rx_buf == nullptr &&
      xfer->len >= DMA_MIN_BYTES) {
    return prv_start_dma(spi, xfer);
  }
#endif

  state->xfer = xfer;
  state->tx_pos = 0U;
  state->rx_pos = 0U;

  (void)prv_pio_service(spi);
  if (state->tx_pos < xfer->len) {
    imsc |= PL022_SSPINT_TX;
  }
  prv_putreg(spi, PL022_SSPIMSC_OFFSET, imsc);

  return 0;
}

void pbl_spi_pl022_irq_handler(const struct pbl_spi_pl022 *spi) {
  uint32_t mis = prv_getreg(spi, PL022_SSPMIS_OFFSET);

  if (mis == 0U) {
    return;
  }

  prv_putreg(spi, PL022_SSPICR_OFFSET, PL022_SSPICR_ALL);

#ifdef CONFIG_DMA
  if (spi->state->dma_draining) {
    prv_rx_flush(spi);
    if ((prv_getreg(spi, PL022_SSPSR_OFFSET) & (PL022_SSPSR_BSY | PL022_SSPSR_RNE)) == 0U) {
      prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
      spi->state->dma_draining = false;
      pbl_spi_bus_complete(&spi->bus, 0);
    }
    return;
  }
#endif

  if ((mis & PL022_SSPINT_ROR) != 0U) {
    prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
    pbl_spi_bus_complete(&spi->bus, -EIO);
    return;
  }

  if (prv_pio_service(spi)) {
    prv_putreg(spi, PL022_SSPIMSC_OFFSET, 0U);
    pbl_spi_bus_complete(&spi->bus, 0);
    return;
  }

  if (spi->state->tx_pos == spi->state->xfer->len) {
    prv_putreg(spi, PL022_SSPIMSC_OFFSET, PL022_SSPINT_RX | PL022_SSPINT_RT | PL022_SSPINT_ROR);
  }
}

const struct pbl_spi_bus_ops pbl_spi_pl022_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .runtime_resume = prv_runtime_resume,
  .runtime_suspend = prv_runtime_suspend,
  .start = prv_start,
};

#include PBL_DT_INSTANCES(arm_pl022)
