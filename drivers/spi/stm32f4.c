/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/stm32f4.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#if defined(CONFIG_DT_HAS_ST_STM32F4_SPI_ENABLED) || defined(CONFIG_DT_HAS_ST_STM32F7_SPI_ENABLED)
#include <pbl/soc/st/idle.h>

#include <hardware/stm32f4_spi.h>

// The controller clock stops in Stop mode
#define IDLE_BLOCK()   pbl_idle_state_block(SOC_STM32_IDLE_STOP)
#define IDLE_RELEASE() pbl_idle_state_release(SOC_STM32_IDLE_STOP)
#elif defined(CONFIG_DT_HAS_GD_GD32E507_SPI_ENABLED)
#include <hardware/gd32_spi.h>

#define STM32F4_SPI_CR1_OFFSET     GD32_SPI_CTL0_OFFSET
#define STM32F4_SPI_CR2_OFFSET     GD32_SPI_CTL1_OFFSET
#define STM32F4_SPI_SR_OFFSET      GD32_SPI_STAT_OFFSET
#define STM32F4_SPI_DR_OFFSET      GD32_SPI_DATA_OFFSET
#define STM32F4_SPI_I2SCFGR_OFFSET GD32_SPI_I2SCTL_OFFSET

#define SPI_CR1_CPHA     SPI_CTL0_CKPH
#define SPI_CR1_CPOL     SPI_CTL0_CKPL
#define SPI_CR1_MSTR     SPI_CTL0_MSTMOD
#define SPI_CR1_BR_MASK  SPI_CTL0_PSC_MASK
#define SPI_CR1_SPE      SPI_CTL0_SPIEN
#define SPI_CR1_LSBFIRST SPI_CTL0_LF
#define SPI_CR1_SSI      SPI_CTL0_SWNSS
#define SPI_CR1_SSM      SPI_CTL0_SWNSSEN

#define SPI_CR2_RXDMAEN SPI_CTL1_DMAREN
#define SPI_CR2_TXDMAEN SPI_CTL1_DMATEN
#define SPI_CR2_RXNEIE  SPI_CTL1_RBNEIE

#define SPI_SR_RXNE SPI_STAT_RBNE
#define SPI_SR_TXE  SPI_STAT_TBE
#define SPI_SR_BSY  SPI_STAT_TRANS

#define IDLE_BLOCK()
#define IDLE_RELEASE()
#endif

#define DMA_MIN_BYTES 16U
#define BR_MAX        7U

// The last frame leaves the shift register within 16 clocks at the slowest rate, after the 4
// frames a FIFO holds
#define BSY_TIMEOUT_US      1000U
#define BSY_TIMEOUT_FIFO_US (5U * BSY_TIMEOUT_US)

static const struct pbl_spi_stm32f4 *prv_spi(const struct pbl_spi_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_spi_stm32f4, bus);
}

static inline uint32_t prv_getreg(const struct pbl_spi_stm32f4 *spi, uint32_t offset) {
  return pbl_readl(spi->base + offset);
}

static inline void prv_putreg(const struct pbl_spi_stm32f4 *spi, uint32_t offset, uint32_t value) {
  pbl_writel(value, spi->base + offset);
}

// With FIFOs, 8-bit frames, each one setting RXNE, as on the controllers without
static uint32_t prv_cr2(const struct pbl_spi_stm32f4 *spi, uint32_t cr2) {
  return spi->fifo ? cr2 | SPI_CR2_FRXTH | PBL_FIELD_PREP(SPI_CR2_DS_MASK, SPI_CR2_DS_8BIT) : cr2;
}

static inline void prv_putcr2(const struct pbl_spi_stm32f4 *spi, uint32_t cr2) {
  prv_putreg(spi, STM32F4_SPI_CR2_OFFSET, prv_cr2(spi, cr2));
}

// Reading the data, then the status, clears an overrun
static void prv_rx_flush(const struct pbl_spi_stm32f4 *spi) {
  (void)pbl_readb(spi->base + STM32F4_SPI_DR_OFFSET);
  while ((prv_getreg(spi, STM32F4_SPI_SR_OFFSET) & SPI_SR_RXNE) != 0U) {
    (void)pbl_readb(spi->base + STM32F4_SPI_DR_OFFSET);
  }
}

static int prv_init(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_stm32f4 *spi = prv_spi(bus);
  int ret;

  ret = pbl_pinctrl_select_state(&spi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&spi->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(spi, STM32F4_SPI_CR1_OFFSET, 0U);
  prv_putcr2(spi, 0U);
  if (!spi->fifo) {
    prv_putreg(spi, STM32F4_SPI_I2SCFGR_OFFSET, 0U);
  }
  (void)pbl_clk_disable(&spi->clk);

  if (spi->dma_tx != nullptr) {
#ifdef CONFIG_DMA
    const struct pbl_dma_slave_config cfg = {
      .dst_addr = spi->base + STM32F4_SPI_DR_OFFSET,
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

  if (spi->dma_rx != nullptr) {
#ifdef CONFIG_DMA
    const struct pbl_dma_slave_config cfg = {
      .src_addr = spi->base + STM32F4_SPI_DR_OFFSET,
      .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(spi->dma_rx, &cfg);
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
  const struct pbl_spi_stm32f4 *spi = prv_spi(bus);
  uint64_t rate_millihz;
  uint32_t rate_hz;
  uint32_t br = 0U;
  uint32_t cr1;
  int ret;

  if (dev->max_hz == 0U) {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(&spi->clk, &rate_millihz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = (uint32_t)(rate_millihz / PBL_MILLIHZ_PER_HZ);
  while ((rate_hz >> (br + 1U)) > dev->max_hz) {
    if (br == BR_MAX) {
      return -EINVAL;
    }
    br++;
  }

  cr1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | PBL_FIELD_PREP(SPI_CR1_BR_MASK, br);
  if ((dev->mode & PBL_SPI_CPOL) != 0U) {
    cr1 |= SPI_CR1_CPOL;
  }
  if ((dev->mode & PBL_SPI_CPHA) != 0U) {
    cr1 |= SPI_CR1_CPHA;
  }
  if ((dev->mode & PBL_SPI_LSB_FIRST) != 0U) {
    cr1 |= SPI_CR1_LSBFIRST;
  }

  spi->state->cr1 = cr1;

  return 0;
}

static void prv_enable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_stm32f4 *spi = prv_spi(bus);

  IDLE_BLOCK();
  (void)pbl_clk_enable(&spi->clk);

  prv_putreg(spi, STM32F4_SPI_CR1_OFFSET, spi->state->cr1);
  prv_putcr2(spi, 0U);
  prv_putreg(spi, STM32F4_SPI_CR1_OFFSET, spi->state->cr1 | SPI_CR1_SPE);
  prv_rx_flush(spi);
}

static void prv_disable(const struct pbl_spi_bus *bus) {
  const struct pbl_spi_stm32f4 *spi = prv_spi(bus);

  prv_putcr2(spi, 0U);
  prv_putreg(spi, STM32F4_SPI_CR1_OFFSET, 0U);
  pbl_irq_clear_pending(spi->irq);

  (void)pbl_clk_disable(&spi->clk);
  IDLE_RELEASE();
}

static void prv_write_next(const struct pbl_spi_stm32f4 *spi) {
  const struct pbl_spi_xfer *xfer = spi->state->xfer;
  const uint8_t *tx = xfer->tx_buf;

  pbl_writeb((tx != nullptr) ? tx[spi->state->pos] : 0U, spi->base + STM32F4_SPI_DR_OFFSET);
}

#ifdef CONFIG_DMA
// The DMA ends with the last frame still going out, and the frames read overrun
static void prv_dma_done(void *arg, int status) {
  const struct pbl_spi_stm32f4 *spi = arg;
  int ret;

  ret = PBL_POLL_BUSY_US(
      (prv_getreg(spi, STM32F4_SPI_SR_OFFSET) & (SPI_SR_TXE | SPI_SR_BSY)) == SPI_SR_TXE, 1U,
      spi->fifo ? BSY_TIMEOUT_FIFO_US : BSY_TIMEOUT_US);
  prv_putcr2(spi, 0U);
  prv_rx_flush(spi);

  pbl_spi_bus_complete(&spi->bus, status != 0 ? status : ret);
}

static int prv_start_dma(const struct pbl_spi_stm32f4 *spi, const struct pbl_spi_xfer *xfer) {
  int ret;

  prv_putcr2(spi, SPI_CR2_TXDMAEN);

  ret = pbl_dma_prep_slave_single(spi->dma_tx, (void *)xfer->tx_buf, xfer->len, PBL_DMA_MEM_TO_DEV,
                                  prv_dma_done, (void *)spi);
  if (ret != 0) {
    prv_putcr2(spi, 0U);
  }

  return ret;
}

// The last frame read ends the transfer: all were written before it
static void prv_dma_rx_done(void *arg, int status) {
  const struct pbl_spi_stm32f4 *spi = arg;

  prv_putcr2(spi, 0U);
  if (status != 0) {
    (void)pbl_dma_terminate(spi->dma_tx);
    prv_rx_flush(spi);
  }

  pbl_spi_bus_complete(&spi->bus, status);
}

static void prv_dma_tx_done(void *arg, int status) {
  const struct pbl_spi_stm32f4 *spi = arg;

  if (status == 0) {
    return;
  }

  prv_putcr2(spi, 0U);
  (void)pbl_dma_terminate(spi->dma_rx);
  prv_rx_flush(spi);
  pbl_spi_bus_complete(&spi->bus, status);
}

// Without data to write, zeros go out from the read buffer: each frame leaves before it is read
static int prv_start_dma_duplex(const struct pbl_spi_stm32f4 *spi,
                                const struct pbl_spi_xfer *xfer) {
  void *tx = (xfer->tx_buf != nullptr) ? (void *)xfer->tx_buf : xfer->rx_buf;
  int ret;

  ret = pbl_dma_prep_slave_single(spi->dma_rx, xfer->rx_buf, xfer->len, PBL_DMA_DEV_TO_MEM,
                                  prv_dma_rx_done, (void *)spi);
  if (ret != 0) {
    return ret;
  }

  if (xfer->tx_buf == nullptr) {
    memset(xfer->rx_buf, 0, xfer->len);
  }

  prv_rx_flush(spi);
  prv_putcr2(spi, SPI_CR2_RXDMAEN);

  ret = pbl_dma_prep_slave_single(spi->dma_tx, tx, xfer->len, PBL_DMA_MEM_TO_DEV, prv_dma_tx_done,
                                  (void *)spi);
  if (ret != 0) {
    prv_putcr2(spi, 0U);
    (void)pbl_dma_terminate(spi->dma_rx);
    return ret;
  }

  prv_putcr2(spi, SPI_CR2_RXDMAEN | SPI_CR2_TXDMAEN);

  return 0;
}

// DMA for transfers long enough, in RAM the controllers reach
static int prv_try_dma(const struct pbl_spi_stm32f4 *spi, const struct pbl_spi_xfer *xfer) {
  if (xfer->len < DMA_MIN_BYTES || spi->dma_tx == nullptr) {
    return -ENOTSUP;
  }

  if (xfer->rx_buf == nullptr) {
    return prv_start_dma(spi, xfer);
  }

  if (spi->dma_rx == nullptr) {
    return -ENOTSUP;
  }

  return prv_start_dma_duplex(spi, xfer);
}
#endif

static int prv_start(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer) {
  const struct pbl_spi_stm32f4 *spi = prv_spi(bus);

#ifdef CONFIG_DMA
  int ret = prv_try_dma(spi, xfer);

  if (ret != -ENOTSUP && ret != -EINVAL) {
    return ret;
  }
#endif

  spi->state->xfer = xfer;
  spi->state->pos = 0U;

  prv_rx_flush(spi);
  prv_putcr2(spi, SPI_CR2_RXNEIE);
  prv_write_next(spi);

  return 0;
}

// A frame is read for each written: the next goes out once the last is in
void pbl_spi_stm32f4_irq_handler(const struct pbl_spi_stm32f4 *spi) {
  struct pbl_spi_stm32f4_state *state = spi->state;
  const struct pbl_spi_xfer *xfer = state->xfer;
  uint8_t *rx;
  uint8_t byte;

  if ((prv_getreg(spi, STM32F4_SPI_SR_OFFSET) & SPI_SR_RXNE) == 0U) {
    return;
  }

  byte = pbl_readb(spi->base + STM32F4_SPI_DR_OFFSET);
  rx = xfer->rx_buf;
  if (rx != nullptr) {
    rx[state->pos] = byte;
  }

  state->pos++;
  if (state->pos < xfer->len) {
    prv_write_next(spi);
    return;
  }

  prv_putcr2(spi, 0U);
  pbl_spi_bus_complete(&spi->bus, 0);
}

const struct pbl_spi_bus_ops pbl_spi_stm32f4_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
};

#include PBL_DT_INSTANCES(gd_gd32e507_spi)
#include PBL_DT_INSTANCES(st_stm32f4_spi)
#include PBL_DT_INSTANCES(st_stm32f7_spi)
