/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/da1453x.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#define SPI_CTRL_OFFSET        0x00U
#define SPI_CONFIG_OFFSET      0x04U
#define SPI_CLOCK_OFFSET       0x08U
#define SPI_FIFO_CONFIG_OFFSET 0x0cU
#define SPI_IRQ_MASK_OFFSET    0x10U
#define SPI_FIFO_STATUS_OFFSET 0x18U
#define SPI_FIFO_READ_OFFSET   0x1cU
#define SPI_FIFO_WRITE_OFFSET  0x20U
#define SPI_CS_CONFIG_OFFSET   0x24U

#define SPI_CTRL_EN                   PBL_BIT(0)
#define SPI_CTRL_TX_EN                PBL_BIT(1)
#define SPI_CTRL_RX_EN                PBL_BIT(2)
#define SPI_CTRL_FIFO_RESET           PBL_BIT(5)
#define SPI_CTRL_CAPTURE_AT_NEXT_EDGE PBL_BIT(6)

#define SPI_CONFIG_MODE_MASK        PBL_GENMASK(1, 0)
#define SPI_CONFIG_WORD_LENGTH_MASK PBL_GENMASK(6, 2)
#define SPI_CONFIG_WORD_LENGTH_8BIT 7U

#define SPI_CLOCK_DIV_MASK        PBL_GENMASK(6, 0)
#define SPI_CLOCK_DIV_MAX         0x7eU
#define SPI_CLOCK_DIV_BYPASS      0x7fU
#define SPI_CLOCK_MASTER_CLK_MODE PBL_BIT(7)

#define SPI_IRQ_MASK_RX_FULL PBL_BIT(1)

// The chip selects are GPIOs, but the controller only shifts with one selected
#define SPI_CS_CONFIG_SELECT_GPIO 4U

#define SPI_FIFO_STATUS_RX_EMPTY PBL_BIT(12)
#define SPI_FIFO_STATUS_TX_FULL  PBL_BIT(13)

#define FIFO_DEPTH 4U

static const struct pbl_spi_da1453x *prv_spi(const struct pbl_spi_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_spi_da1453x, bus);
}

static inline uint16_t prv_getreg(const struct pbl_spi_da1453x *spi, uint32_t offset) {
  return pbl_readw(spi->base + offset);
}

static inline void prv_putreg(const struct pbl_spi_da1453x *spi, uint32_t offset, uint32_t value) {
  pbl_writew((uint16_t)value, spi->base + offset);
}

static int prv_init(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_da1453x *spi = prv_spi(bus);
  int ret;

  ret = pbl_clk_init(&spi->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&spi->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(spi, SPI_CTRL_OFFSET, 0U);
  prv_putreg(spi, SPI_IRQ_MASK_OFFSET, 0U);
  // The receive interrupt as soon as a byte is in
  prv_putreg(spi, SPI_CS_CONFIG_OFFSET, 0U);
  prv_putreg(spi, SPI_FIFO_CONFIG_OFFSET, 0U);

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
  const struct pbl_spi_da1453x *spi = prv_spi(bus);
  uint64_t clk_mhz;
  uint64_t max_mhz;
  uint32_t div;
  uint32_t ctrl = SPI_CTRL_EN | SPI_CTRL_TX_EN | SPI_CTRL_RX_EN;
  int ret;

  if (dev->max_hz == 0U) {
    return -EINVAL;
  }

  if ((dev->mode & PBL_SPI_LSB_FIRST) != 0U) {
    return -ENOTSUP;
  }

  ret = pbl_clk_get_rate(&spi->clk, &clk_mhz);
  if (ret != 0) {
    return ret;
  }

  // The controller clock as is, or divided by 2 * (DIV + 1)
  max_mhz = (uint64_t)dev->max_hz * PBL_MILLIHZ_PER_HZ;
  if (clk_mhz <= max_mhz) {
    div = SPI_CLOCK_DIV_BYPASS;
    // Data comes back too late for the edge it is due on
    ctrl |= SPI_CTRL_CAPTURE_AT_NEXT_EDGE;
  } else {
    div = (uint32_t)PBL_DIV_ROUND_UP(clk_mhz, 2U * max_mhz) - 1U;
    if (div > SPI_CLOCK_DIV_MAX) {
      return -EINVAL;
    }
  }

  // CPOL and CPHA give the mode number
  prv_putreg(
      spi, SPI_CONFIG_OFFSET,
      PBL_FIELD_PREP(SPI_CONFIG_WORD_LENGTH_MASK, SPI_CONFIG_WORD_LENGTH_8BIT) |
          PBL_FIELD_PREP(SPI_CONFIG_MODE_MASK, (((dev->mode & PBL_SPI_CPOL) != 0U) ? 2U : 0U) |
                                                   (((dev->mode & PBL_SPI_CPHA) != 0U) ? 1U : 0U)));
  prv_putreg(spi, SPI_CLOCK_OFFSET,
             SPI_CLOCK_MASTER_CLK_MODE | PBL_FIELD_PREP(SPI_CLOCK_DIV_MASK, div));
  spi->xfer_state->ctrl = (uint16_t)ctrl;

  return 0;
}

static void prv_enable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_da1453x *spi = prv_spi(bus);

  prv_putreg(spi, SPI_CTRL_OFFSET, spi->xfer_state->ctrl | SPI_CTRL_FIFO_RESET);
  prv_putreg(spi, SPI_CS_CONFIG_OFFSET, SPI_CS_CONFIG_SELECT_GPIO);
}

static void prv_disable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_da1453x *spi = prv_spi(bus);

  prv_putreg(spi, SPI_IRQ_MASK_OFFSET, 0U);
  prv_putreg(spi, SPI_CS_CONFIG_OFFSET, 0U);
  prv_putreg(spi, SPI_CTRL_OFFSET, 0U);
  pbl_irq_clear_pending(spi->irq);
}

// Keeps at most a FIFO of words in flight, so the receive FIFO never overflows
static void prv_fill(const struct pbl_spi_da1453x *spi) {
  struct pbl_spi_da1453x_state *st = spi->xfer_state;
  const struct pbl_spi_xfer *xfer = st->xfer;
  const uint8_t *tx = xfer->tx_buf;

  while (st->tx < xfer->len && st->tx - st->rx < FIFO_DEPTH &&
         (prv_getreg(spi, SPI_FIFO_STATUS_OFFSET) & SPI_FIFO_STATUS_TX_FULL) == 0U) {
    prv_putreg(spi, SPI_FIFO_WRITE_OFFSET, (tx != nullptr) ? tx[st->tx] : 0U);
    st->tx++;
  }
}

static int prv_start(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer) {
  const struct pbl_spi_da1453x *spi = prv_spi(bus);
  struct pbl_spi_da1453x_state *st = spi->xfer_state;

  if (xfer->len == 0U) {
    return -EINVAL;
  }

  st->xfer = xfer;
  st->tx = 0U;
  st->rx = 0U;

  // Out of reset, the FIFOs start empty
  pbl_modifyw(SPI_CTRL_FIFO_RESET, 0U, spi->base + SPI_CTRL_OFFSET);
  prv_fill(spi);
  prv_putreg(spi, SPI_IRQ_MASK_OFFSET, SPI_IRQ_MASK_RX_FULL);

  return 0;
}

void pbl_spi_da1453x_irq_handler(const struct pbl_spi_da1453x *spi) {
  struct pbl_spi_da1453x_state *st = spi->xfer_state;
  const struct pbl_spi_xfer *xfer = st->xfer;

  if (xfer == nullptr) {
    prv_putreg(spi, SPI_IRQ_MASK_OFFSET, 0U);
    return;
  }

  while ((prv_getreg(spi, SPI_FIFO_STATUS_OFFSET) & SPI_FIFO_STATUS_RX_EMPTY) == 0U &&
         st->rx < st->tx) {
    uint8_t data = (uint8_t)prv_getreg(spi, SPI_FIFO_READ_OFFSET);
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

  prv_putreg(spi, SPI_IRQ_MASK_OFFSET, 0U);
  pbl_modifyw(0U, SPI_CTRL_FIFO_RESET, spi->base + SPI_CTRL_OFFSET);
  st->xfer = nullptr;
  pbl_spi_bus_complete(&spi->bus, 0);
}

const struct pbl_spi_bus_ops pbl_spi_da1453x_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
};

#include PBL_DT_INSTANCES(renesas_da14535_spi_spi)
