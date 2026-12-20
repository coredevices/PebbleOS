/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/uart/dw_apb.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

// Register numbers, scaled by the register stride
#define UART_RBR 0x00U
#define UART_THR 0x00U
#define UART_DLL 0x00U
#define UART_IER 0x01U
#define UART_DLH 0x01U
#define UART_FCR 0x02U
#define UART_LCR 0x03U
#define UART_LSR 0x05U
#define UART_USR 0x1fU
#define UART_DLF 0x30U

#define UART_IER_ERBFI PBL_BIT(0)
#define UART_IER_ETBEI PBL_BIT(1)
#define UART_IER_ELSI  PBL_BIT(2)

#define UART_FCR_FIFOE  PBL_BIT(0)
#define UART_FCR_RFIFOR PBL_BIT(1)
#define UART_FCR_XFIFOR PBL_BIT(2)

#define UART_LCR_DLS_8BIT PBL_GENMASK(1, 0)
#define UART_LCR_PEN      PBL_BIT(3)
#define UART_LCR_EPS      PBL_BIT(4)
#define UART_LCR_DLAB     PBL_BIT(7)

#define UART_LSR_DR   PBL_BIT(0)
#define UART_LSR_THRE PBL_BIT(5)
#define UART_LSR_TEMT PBL_BIT(6)

#define UART_USR_BUSY PBL_BIT(0)

#define UART_DLF_MASK PBL_GENMASK(3, 0)

// Divisor in sixteenths: the integer part goes to DLH:DLL, the rest to DLF
#define UART_DIV_FRAC_BITS 4U
#define UART_DIV_MAX       0xffffU

// The smallest FIFO the block is built with, which an empty transmitter takes at once
#define UART_FIFO_SIZE 16U

// Largest baud rate error a receiver tolerates, in percent
#define UART_BAUD_ERR_MAX 3U

static const struct pbl_uart_dw_apb *prv_dw(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_dw_apb, uart);
}

static uint32_t prv_getreg(const struct pbl_uart_dw_apb *dw, uint32_t reg) {
  uintptr_t addr = dw->base + (reg << dw->reg_shift);

  switch (dw->io_width) {
    case 1U:
      return pbl_readb(addr);
    case 2U:
      return pbl_readw(addr);
    default:
      return pbl_readl(addr);
  }
}

static void prv_putreg(const struct pbl_uart_dw_apb *dw, uint32_t reg, uint32_t value) {
  uintptr_t addr = dw->base + (reg << dw->reg_shift);

  switch (dw->io_width) {
    case 1U:
      pbl_writeb((uint8_t)value, addr);
      break;
    case 2U:
      pbl_writew((uint16_t)value, addr);
      break;
    default:
      pbl_writel(value, addr);
      break;
  }
}

static void prv_modify(const struct pbl_uart_dw_apb *dw, uint32_t reg, uint32_t clear,
                       uint32_t set) {
  prv_putreg(dw, reg, (prv_getreg(dw, reg) & ~clear) | set);
}

static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);

  while ((prv_getreg(dw, UART_LSR) & UART_LSR_TEMT) == 0U) {
  }
}

static int prv_early_init(const struct pbl_uart *uart) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);
  int ret;

  ret = pbl_clk_init(&dw->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&dw->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(dw, UART_IER, 0U);
  prv_putreg(dw, UART_FCR, UART_FCR_FIFOE | UART_FCR_RFIFOR | UART_FCR_XFIFOR);

  if (dw->pinctrl.states[PBL_PINCTRL_STATE_DEFAULT] != nullptr) {
    ret = pbl_pinctrl_select_state(&dw->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);

  if (!uart->state->early) {
    int ret = prv_early_init(uart);

    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(dw->irq);

  return 0;
}

// DLF reads back as zero where the block has no fractional divisor
static bool prv_has_dlf(const struct pbl_uart_dw_apb *dw) {
  prv_putreg(dw, UART_DLF, UART_DLF_MASK);
  if (prv_getreg(dw, UART_DLF) == 0U) {
    return false;
  }
  prv_putreg(dw, UART_DLF, 0U);

  return true;
}

static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);
  uint32_t lcr = UART_LCR_DLS_8BIT;
  uint64_t clk_mhz;
  uint64_t baud_mhz;
  uint64_t div16;
  uint64_t err_mhz;
  int ret;

  ret = pbl_clk_get_rate(&dw->clk, &clk_mhz);
  if (ret != 0) {
    return ret;
  }

  if (cfg->baudrate == 0U) {
    return -EINVAL;
  }

  // clk / (16 * divisor), the divisor in sixteenths
  baud_mhz = (uint64_t)cfg->baudrate * PBL_MILLIHZ_PER_HZ;
  div16 = PBL_DIV_ROUND_CLOSEST(clk_mhz, baud_mhz);
  if (!prv_has_dlf(dw)) {
    div16 = PBL_DIV_ROUND_CLOSEST(div16, 1U << UART_DIV_FRAC_BITS) << UART_DIV_FRAC_BITS;
  }
  if ((div16 >> UART_DIV_FRAC_BITS) == 0U || (div16 >> UART_DIV_FRAC_BITS) > UART_DIV_MAX) {
    return -ENOTSUP;
  }

  err_mhz = clk_mhz / div16;
  err_mhz = err_mhz > baud_mhz ? err_mhz - baud_mhz : baud_mhz - err_mhz;
  if (err_mhz * 100U > baud_mhz * UART_BAUD_ERR_MAX) {
    return -ENOTSUP;
  }

  switch (cfg->parity) {
    case PBL_UART_PARITY_NONE:
      break;
    case PBL_UART_PARITY_ODD:
      lcr |= UART_LCR_PEN;
      break;
    case PBL_UART_PARITY_EVEN:
      lcr |= UART_LCR_PEN | UART_LCR_EPS;
      break;
    default:
      return -ENOTSUP;
  }

  if (cfg->flow_ctrl != PBL_UART_FLOW_CTRL_NONE) {
    return -ENOTSUP;
  }

  // The divisor latch is only written while the port is idle
  prv_flush(uart);
  while ((prv_getreg(dw, UART_USR) & UART_USR_BUSY) != 0U) {
    (void)prv_getreg(dw, UART_RBR);
  }

  prv_putreg(dw, UART_LCR, UART_LCR_DLAB);
  prv_putreg(dw, UART_DLL, (uint32_t)(div16 >> UART_DIV_FRAC_BITS) & 0xffU);
  prv_putreg(dw, UART_DLH, (uint32_t)(div16 >> (UART_DIV_FRAC_BITS + 8U)) & 0xffU);
  prv_putreg(dw, UART_DLF, (uint32_t)div16 & UART_DLF_MASK);
  prv_putreg(dw, UART_LCR, lcr);

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);

  while ((prv_getreg(dw, UART_LSR) & UART_LSR_THRE) == 0U) {
  }
  prv_putreg(dw, UART_THR, c);
}

// The FIFO takes a burst each time it empties
static void prv_tx_next(const struct pbl_uart_dw_apb *dw) {
  const uint8_t *data;
  size_t len;

  if ((prv_getreg(dw, UART_LSR) & UART_LSR_THRE) == 0U) {
    return;
  }

  len = pbl_uart_tx_claim(&dw->uart, &data);
  if (len == 0U) {
    prv_modify(dw, UART_IER, UART_IER_ETBEI, 0U);
    pbl_uart_tx_idle(&dw->uart);
    return;
  }

  len = PBL_MIN(len, UART_FIFO_SIZE);
  for (size_t i = 0U; i < len; i++) {
    prv_putreg(dw, UART_THR, data[i]);
  }
  pbl_uart_tx_done(&dw->uart, len);
}

static void prv_tx_start(const struct pbl_uart *uart) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);

  prv_modify(dw, UART_IER, 0U, UART_IER_ETBEI);
  prv_tx_next(dw);
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  prv_modify(prv_dw(uart), UART_IER, UART_IER_ETBEI, 0U);
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  const struct pbl_uart_dw_apb *dw = prv_dw(uart);

  while ((prv_getreg(dw, UART_LSR) & UART_LSR_DR) != 0U) {
    (void)prv_getreg(dw, UART_RBR);
  }

  prv_modify(dw, UART_IER, 0U, UART_IER_ERBFI | UART_IER_ELSI);

  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  prv_modify(prv_dw(uart), UART_IER, UART_IER_ERBFI | UART_IER_ELSI, 0U);
}

void pbl_uart_dw_apb_irq_handler(const struct pbl_uart_dw_apb *dw) {
  if ((prv_getreg(dw, UART_IER) & UART_IER_ETBEI) != 0U) {
    prv_tx_next(dw);
  }

  // Reading LSR clears the line status, reading RBR the data available and the time-out
  while ((prv_getreg(dw, UART_LSR) & UART_LSR_DR) != 0U) {
    uint8_t c = (uint8_t)prv_getreg(dw, UART_RBR);

    if (!dw->uart.state->rx_enabled || !pbl_uart_receive(&dw->uart, c)) {
      break;
    }
  }

  // A write to LCR while busy raises the busy detect interrupt, cleared by reading USR
  (void)prv_getreg(dw, UART_USR);
}

const struct pbl_uart_ops pbl_uart_dw_apb_ops = {
  .init = prv_init,
  .early_init = prv_early_init,
  .configure = prv_configure,
  .poll_out = prv_poll_out,
  .flush = prv_flush,
  .tx_start = prv_tx_start,
  .tx_stop = prv_tx_stop,
  .rx_enable = prv_rx_enable,
  .rx_disable = prv_rx_disable,
};

#include PBL_DT_INSTANCES(snps_dw_apb_uart)
