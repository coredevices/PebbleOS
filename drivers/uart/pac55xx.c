/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/uart/pac55xx.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/pac55xx_scc.h>

#define UART_RBR_OFFSET 0x00U
#define UART_THR_OFFSET 0x04U
#define UART_DLR_OFFSET 0x08U
#define UART_IER_OFFSET 0x0cU
#define UART_FCR_OFFSET 0x14U
#define UART_LCR_OFFSET 0x18U
#define UART_LSR_OFFSET 0x20U

#define UART_DLR_MAX 0xffffU

// Largest baud rate error a receiver tolerates, in percent
#define UART_BAUD_ERR_MAX 3U

#define UART_IER_RBRIE PBL_BIT(0)
#define UART_IER_THRIE PBL_BIT(1)
#define UART_IER_RLSIE PBL_BIT(2)

#define UART_FCR_FIFOEN    PBL_BIT(0)
#define UART_FCR_RXFIFORST PBL_BIT(1)
#define UART_FCR_TXFIFORST PBL_BIT(2)

#define UART_LCR_WLS_8BIT  PBL_GENMASK(1, 0)
#define UART_LCR_PEN       PBL_BIT(3)
#define UART_LCR_PSEL_MSK  PBL_GENMASK(5, 4)
#define UART_LCR_PSEL_ODD  0U
#define UART_LCR_PSEL_EVEN 1U

#define UART_LSR_RDR  PBL_BIT(0)
#define UART_LSR_THRE PBL_BIT(5)
#define UART_LSR_TEMT PBL_BIT(6)

static const struct pbl_uart_pac55xx *prv_pac(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_pac55xx, uart);
}

static inline uint32_t prv_getreg(const struct pbl_uart_pac55xx *pac, uint32_t offset) {
  return pbl_readl(pac->base + offset);
}

static inline void prv_putreg(const struct pbl_uart_pac55xx *pac, uint32_t offset, uint32_t value) {
  pbl_writel(value, pac->base + offset);
}

static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);

  while ((prv_getreg(pac, UART_LSR_OFFSET) & UART_LSR_TEMT) == 0U) {
  }
}

static int prv_early_init(const struct pbl_uart *uart) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);
  int ret;

  ret = pbl_clk_init(&pac->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&pac->clk);
  if (ret != 0) {
    return ret;
  }

  // The SCC selects UART mode, which the registers follow
  pbl_irq_lock();
  pbl_modifyl(0U, PBL_BIT(pac->mode_bit), pac->scc + PAC55XX_SCC_CCSCTL_OFFSET);
  pbl_irq_unlock();

  prv_putreg(pac, UART_IER_OFFSET, 0U);
  prv_putreg(pac, UART_FCR_OFFSET, UART_FCR_FIFOEN);
  prv_putreg(pac, UART_FCR_OFFSET, UART_FCR_FIFOEN | UART_FCR_RXFIFORST | UART_FCR_TXFIFORST);

  if (pac->pinctrl.states[PBL_PINCTRL_STATE_DEFAULT] != nullptr) {
    ret = pbl_pinctrl_select_state(&pac->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);

  if (!uart->state->early) {
    int ret = prv_early_init(uart);

    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(pac->irq);

  return 0;
}

static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);
  uint32_t lcr = UART_LCR_WLS_8BIT;
  uint64_t clk_mhz;
  uint64_t baud_mhz;
  uint64_t div;
  uint64_t err_mhz;
  int ret;

  ret = pbl_clk_get_rate(&pac->clk, &clk_mhz);
  if (ret != 0) {
    return ret;
  }

  if (cfg->baudrate == 0U) {
    return -EINVAL;
  }

  baud_mhz = (uint64_t)cfg->baudrate * PBL_MILLIHZ_PER_HZ;
  div = PBL_DIV_ROUND_CLOSEST(clk_mhz, baud_mhz * 16U);
  if (div == 0U || div > UART_DLR_MAX) {
    return -ENOTSUP;
  }

  err_mhz = clk_mhz / (div * 16U);
  err_mhz = err_mhz > baud_mhz ? err_mhz - baud_mhz : baud_mhz - err_mhz;
  if (err_mhz * 100U > baud_mhz * UART_BAUD_ERR_MAX) {
    return -ENOTSUP;
  }

  switch (cfg->parity) {
    case PBL_UART_PARITY_NONE:
      break;
    case PBL_UART_PARITY_ODD:
      lcr |= UART_LCR_PEN | PBL_FIELD_PREP(UART_LCR_PSEL_MSK, UART_LCR_PSEL_ODD);
      break;
    case PBL_UART_PARITY_EVEN:
      lcr |= UART_LCR_PEN | PBL_FIELD_PREP(UART_LCR_PSEL_MSK, UART_LCR_PSEL_EVEN);
      break;
    default:
      return -ENOTSUP;
  }

  if (cfg->flow_ctrl != PBL_UART_FLOW_CTRL_NONE) {
    return -ENOTSUP;
  }

  prv_flush(uart);
  prv_putreg(pac, UART_DLR_OFFSET, (uint32_t)div);
  prv_putreg(pac, UART_LCR_OFFSET, lcr);

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);

  while ((prv_getreg(pac, UART_LSR_OFFSET) & UART_LSR_THRE) == 0U) {
  }
  prv_putreg(pac, UART_THR_OFFSET, c);
}

// One byte each time the transmitter is empty
static void prv_tx_next(const struct pbl_uart_pac55xx *pac) {
  const uint8_t *data;

  if ((prv_getreg(pac, UART_LSR_OFFSET) & UART_LSR_THRE) == 0U) {
    return;
  }

  if (pbl_uart_tx_claim(&pac->uart, &data) == 0U) {
    pbl_modifyl(UART_IER_THRIE, 0U, pac->base + UART_IER_OFFSET);
    pbl_uart_tx_idle(&pac->uart);
    return;
  }

  prv_putreg(pac, UART_THR_OFFSET, data[0]);
  pbl_uart_tx_done(&pac->uart, 1U);
}

static void prv_tx_start(const struct pbl_uart *uart) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);

  pbl_modifyl(0U, UART_IER_THRIE, pac->base + UART_IER_OFFSET);
  prv_tx_next(pac);
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  pbl_modifyl(UART_IER_THRIE, 0U, prv_pac(uart)->base + UART_IER_OFFSET);
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  const struct pbl_uart_pac55xx *pac = prv_pac(uart);

  while ((prv_getreg(pac, UART_LSR_OFFSET) & UART_LSR_RDR) != 0U) {
    (void)prv_getreg(pac, UART_RBR_OFFSET);
  }

  pbl_modifyl(0U, UART_IER_RBRIE | UART_IER_RLSIE, pac->base + UART_IER_OFFSET);

  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  pbl_modifyl(UART_IER_RBRIE | UART_IER_RLSIE, 0U, prv_pac(uart)->base + UART_IER_OFFSET);
}

void pbl_uart_pac55xx_irq_handler(const struct pbl_uart_pac55xx *pac) {
  if ((prv_getreg(pac, UART_IER_OFFSET) & UART_IER_THRIE) != 0U) {
    prv_tx_next(pac);
  }

  // Reading LSR clears the line status, reading RBR the data available and the time-out
  while ((prv_getreg(pac, UART_LSR_OFFSET) & UART_LSR_RDR) != 0U) {
    uint8_t c = (uint8_t)prv_getreg(pac, UART_RBR_OFFSET);

    if (!pac->uart.state->rx_enabled || !pbl_uart_receive(&pac->uart, c)) {
      break;
    }
  }
}

const struct pbl_uart_ops pbl_uart_pac55xx_ops = {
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

#include PBL_DT_INSTANCES(qorvo_pac55723_uart)
