/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/pac55xx.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/pac55xx_scc.h>

#define SSP_CON_OFFSET  0x00U
#define SSP_STAT_OFFSET 0x04U
#define SSP_DAT_OFFSET  0x08U
#define SSP_CLK_OFFSET  0x0cU
#define SSP_IMSC_OFFSET 0x10U
#define SSP_ICLR_OFFSET 0x1cU
#define SSP_SSCR_OFFSET 0x28U

#define SSP_CON_DSS_MASK PBL_GENMASK(4, 0)
#define SSP_CON_DSS_8BIT 7U
#define SSP_CON_CPO      PBL_BIT(7)
#define SSP_CON_CPH      PBL_BIT(8)
#define SSP_CON_SSPEN    PBL_BIT(11)
#define SSP_CON_LSBFIRST PBL_BIT(13)

#define SSP_STAT_TNF PBL_BIT(1)
#define SSP_STAT_RNE PBL_BIT(2)

#define SSP_CLK_N_MASK PBL_GENMASK(7, 0)
#define SSP_CLK_M_MASK PBL_GENMASK(15, 8)
#define SSP_CLK_N_MAX  254U
#define SSP_CLK_M_MAX  255U

#define SSP_IMSC_RTIM PBL_BIT(1)
#define SSP_IMSC_RXIM PBL_BIT(2)

#define SSP_ICLR_ROIC PBL_BIT(0)
#define SSP_ICLR_RTIC PBL_BIT(1)

// Chip selects are GPIOs, so the SS pin is left to the controller unused
#define SSP_SSCR_SWSEL PBL_BIT(2)
#define SSP_SSCR_SWSS  PBL_BIT(3)

#define FIFO_DEPTH 8U

static const struct pbl_spi_pac55xx *prv_spi(const struct pbl_spi_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_spi_pac55xx, bus);
}

static inline uint32_t prv_getreg(const struct pbl_spi_pac55xx *spi, uint32_t offset) {
  return pbl_readl(spi->base + offset);
}

static inline void prv_putreg(const struct pbl_spi_pac55xx *spi, uint32_t offset, uint32_t value) {
  pbl_writel(value, spi->base + offset);
}

static int prv_init(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_pac55xx *spi = prv_spi(bus);
  int ret;

  ret = pbl_clk_init(&spi->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&spi->clk);
  if (ret != 0) {
    return ret;
  }

  // The SCC selects SPI mode, which the registers follow
  pbl_irq_lock();
  pbl_modifyl(PBL_BIT(spi->mode_bit), 0U, spi->scc + PAC55XX_SCC_CCSCTL_OFFSET);
  pbl_irq_unlock();

  prv_putreg(spi, SSP_CON_OFFSET, 0U);
  prv_putreg(spi, SSP_IMSC_OFFSET, 0U);
  prv_putreg(spi, SSP_SSCR_OFFSET, SSP_SSCR_SWSEL | SSP_SSCR_SWSS);

  if (spi->pinctrl.states[PBL_PINCTRL_STATE_DEFAULT] != nullptr) {
    ret = pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(spi->irq);

  return 0;
}

static int prv_configure(const struct pbl_spi_bus *bus, const struct pbl_spi_dev *dev) {
  const struct pbl_spi_pac55xx *spi = prv_spi(bus);
  uint32_t best_m = 0U;
  uint32_t best_n = 0U;
  uint32_t best = UINT32_MAX;
  uint64_t pclk_mhz;
  uint32_t div;
  uint32_t con = PBL_FIELD_PREP(SSP_CON_DSS_MASK, SSP_CON_DSS_8BIT);
  int ret;

  if (dev->max_hz == 0U) {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(&spi->clk, &pclk_mhz);
  if (ret != 0) {
    return ret;
  }

  // The smallest (M + 1) * N, N even, at or above PCLK / max_hz
  div = (uint32_t)PBL_DIV_ROUND_UP(pclk_mhz, (uint64_t)dev->max_hz * PBL_MILLIHZ_PER_HZ);
  for (uint32_t n = 2U; n <= SSP_CLK_N_MAX; n += 2U) {
    uint32_t m1 = PBL_DIV_ROUND_UP(div, n);

    if (m1 == 0U) {
      m1 = 1U;
    }
    if (m1 - 1U <= SSP_CLK_M_MAX && m1 * n < best) {
      best = m1 * n;
      best_m = m1 - 1U;
      best_n = n;
    }
  }

  if (best == UINT32_MAX) {
    return -EINVAL;
  }

  if ((dev->mode & PBL_SPI_CPOL) != 0U) {
    con |= SSP_CON_CPO;
  }

  if ((dev->mode & PBL_SPI_CPHA) != 0U) {
    con |= SSP_CON_CPH;
  }

  if ((dev->mode & PBL_SPI_LSB_FIRST) != 0U) {
    con |= SSP_CON_LSBFIRST;
  }

  prv_putreg(spi, SSP_CON_OFFSET, con);
  prv_putreg(spi, SSP_CLK_OFFSET,
             PBL_FIELD_PREP(SSP_CLK_M_MASK, best_m) | PBL_FIELD_PREP(SSP_CLK_N_MASK, best_n));

  return 0;
}

static void prv_enable(const struct pbl_spi_bus *bus) {
  pbl_modifyl(0U, SSP_CON_SSPEN, prv_spi(bus)->base + SSP_CON_OFFSET);
}

static void prv_disable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_pac55xx *spi = prv_spi(bus);

  prv_putreg(spi, SSP_IMSC_OFFSET, 0U);
  pbl_modifyl(SSP_CON_SSPEN, 0U, spi->base + SSP_CON_OFFSET);
  pbl_irq_clear_pending(spi->irq);
}

// Keeps at most a FIFO of frames in flight, so the receive FIFO never overflows
static void prv_fill(const struct pbl_spi_pac55xx *spi) {
  struct pbl_spi_pac55xx_state *st = spi->xfer_state;
  const struct pbl_spi_xfer *xfer = st->xfer;
  const uint8_t *tx = xfer->tx_buf;

  while (st->tx < xfer->len && st->tx - st->rx < FIFO_DEPTH &&
         (prv_getreg(spi, SSP_STAT_OFFSET) & SSP_STAT_TNF) != 0U) {
    prv_putreg(spi, SSP_DAT_OFFSET, (tx != nullptr) ? tx[st->tx] : 0U);
    st->tx++;
  }
}

static int prv_start(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer) {
  const struct pbl_spi_pac55xx *spi = prv_spi(bus);
  struct pbl_spi_pac55xx_state *st = spi->xfer_state;

  if (xfer->len == 0U) {
    return -EINVAL;
  }

  st->xfer = xfer;
  st->tx = 0U;
  st->rx = 0U;

  prv_putreg(spi, SSP_ICLR_OFFSET, SSP_ICLR_ROIC | SSP_ICLR_RTIC);
  prv_fill(spi);
  prv_putreg(spi, SSP_IMSC_OFFSET, SSP_IMSC_RXIM | SSP_IMSC_RTIM);

  return 0;
}

void pbl_spi_pac55xx_irq_handler(const struct pbl_spi_pac55xx *spi) {
  struct pbl_spi_pac55xx_state *st = spi->xfer_state;
  const struct pbl_spi_xfer *xfer = st->xfer;

  prv_putreg(spi, SSP_ICLR_OFFSET, SSP_ICLR_RTIC);

  if (xfer == nullptr) {
    prv_putreg(spi, SSP_IMSC_OFFSET, 0U);
    return;
  }

  while ((prv_getreg(spi, SSP_STAT_OFFSET) & SSP_STAT_RNE) != 0U && st->rx < st->tx) {
    uint8_t data = (uint8_t)prv_getreg(spi, SSP_DAT_OFFSET);
    uint8_t *rx = xfer->rx_buf;

    if (rx != nullptr) {
      rx[st->rx] = data;
    }
    st->rx++;
  }

  if (st->rx < xfer->len) {
    prv_fill(spi);
    return;
  }

  prv_putreg(spi, SSP_IMSC_OFFSET, 0U);
  st->xfer = nullptr;
  pbl_spi_bus_complete(&spi->bus, 0);
}

const struct pbl_spi_bus_ops pbl_spi_pac55xx_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
};

#include PBL_DT_INSTANCES(qorvo_pac55723_spi)
