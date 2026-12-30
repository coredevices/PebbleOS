/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/uart/gd32.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#define USART_STAT0_OFFSET 0x00U
#define USART_DATA_OFFSET  0x04U
#define USART_BAUD_OFFSET  0x08U
#define USART_CTL0_OFFSET  0x0cU
#define USART_CTL1_OFFSET  0x10U
#define USART_CTL2_OFFSET  0x14U

#define USART_STAT0_ORERR PBL_BIT(3)
#define USART_STAT0_RBNE  PBL_BIT(5)
#define USART_STAT0_TC    PBL_BIT(6)
#define USART_STAT0_TBE   PBL_BIT(7)

// Divider of the clock over 16, with 4 fractional bits
#define USART_BAUD_MIN 0x10U
#define USART_BAUD_MAX 0xffffU

#define USART_CTL0_REN    PBL_BIT(2)
#define USART_CTL0_TEN    PBL_BIT(3)
#define USART_CTL0_RBNEIE PBL_BIT(5)
#define USART_CTL0_TBEIE  PBL_BIT(7)
#define USART_CTL0_PM     PBL_BIT(9)
#define USART_CTL0_PCEN   PBL_BIT(10)
#define USART_CTL0_WL     PBL_BIT(12)
#define USART_CTL0_UEN    PBL_BIT(13)

#define USART_CTL2_RTSEN PBL_BIT(8)
#define USART_CTL2_CTSEN PBL_BIT(9)

static const struct pbl_uart_gd32 *prv_gd32(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_gd32, uart);
}

static inline uint32_t prv_getreg(const struct pbl_uart_gd32 *gd32, uint32_t offset) {
  return pbl_readl(gd32->base + offset);
}

static inline void prv_putreg(const struct pbl_uart_gd32 *gd32, uint32_t offset, uint32_t value) {
  pbl_writel(value, gd32->base + offset);
}

static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);

  if ((prv_getreg(gd32, USART_CTL0_OFFSET) & USART_CTL0_TEN) == 0U) {
    return;
  }

  while ((prv_getreg(gd32, USART_STAT0_OFFSET) & USART_STAT0_TC) == 0U) {
  }
}

static int prv_early_init(const struct pbl_uart *uart) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);
  int ret;

  ret = pbl_clk_init(&gd32->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&gd32->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(gd32, USART_CTL0_OFFSET, 0U);
  prv_putreg(gd32, USART_CTL1_OFFSET, 0U);
  prv_putreg(gd32, USART_CTL2_OFFSET, 0U);

  if (gd32->pinctrl.states[PBL_PINCTRL_STATE_DEFAULT] != nullptr) {
    ret = pbl_pinctrl_select_state(&gd32->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);

  if (!uart->state->early) {
    int ret = prv_early_init(uart);

    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(gd32->irq);

  return 0;
}

static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);
  uint32_t ctl0 = USART_CTL0_UEN | USART_CTL0_TEN | USART_CTL0_REN;
  uint32_t ctl2 = 0U;
  uint64_t clk_mhz;
  uint64_t div;
  int ret;

  ret = pbl_clk_get_rate(&gd32->clk, &clk_mhz);
  if (ret != 0) {
    return ret;
  }

  if (cfg->baudrate == 0U) {
    return -EINVAL;
  }

  div = PBL_DIV_ROUND_CLOSEST(clk_mhz, (uint64_t)cfg->baudrate * PBL_MILLIHZ_PER_HZ);
  if (div < USART_BAUD_MIN || div > USART_BAUD_MAX) {
    return -ENOTSUP;
  }

  // The parity bit takes the place of the last data bit: 8 data bits need a 9-bit word
  switch (cfg->parity) {
    case PBL_UART_PARITY_NONE:
      break;
    case PBL_UART_PARITY_ODD:
      ctl0 |= USART_CTL0_WL | USART_CTL0_PCEN | USART_CTL0_PM;
      break;
    case PBL_UART_PARITY_EVEN:
      ctl0 |= USART_CTL0_WL | USART_CTL0_PCEN;
      break;
    default:
      return -ENOTSUP;
  }

  switch (cfg->flow_ctrl) {
    case PBL_UART_FLOW_CTRL_NONE:
      break;
    case PBL_UART_FLOW_CTRL_RTS_CTS:
      if (!gd32->flow_ctrl) {
        return -ENOTSUP;
      }
      ctl2 |= USART_CTL2_RTSEN | USART_CTL2_CTSEN;
      break;
    default:
      return -ENOTSUP;
  }

  prv_flush(uart);

  ctl0 |= prv_getreg(gd32, USART_CTL0_OFFSET) & (USART_CTL0_RBNEIE | USART_CTL0_TBEIE);
  prv_putreg(gd32, USART_CTL0_OFFSET, 0U);
  prv_putreg(gd32, USART_BAUD_OFFSET, (uint32_t)div);
  prv_putreg(gd32, USART_CTL2_OFFSET, ctl2);
  prv_putreg(gd32, USART_CTL0_OFFSET, ctl0);

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);

  while ((prv_getreg(gd32, USART_STAT0_OFFSET) & USART_STAT0_TBE) == 0U) {
  }

  prv_putreg(gd32, USART_DATA_OFFSET, c);
}

// One byte each time the transmit buffer is empty
static void prv_tx_next(const struct pbl_uart_gd32 *gd32) {
  const uint8_t *data;

  if ((prv_getreg(gd32, USART_STAT0_OFFSET) & USART_STAT0_TBE) == 0U) {
    return;
  }

  if (pbl_uart_tx_claim(&gd32->uart, &data) == 0U) {
    pbl_modifyl(USART_CTL0_TBEIE, 0U, gd32->base + USART_CTL0_OFFSET);
    pbl_uart_tx_idle(&gd32->uart);
    return;
  }

  prv_putreg(gd32, USART_DATA_OFFSET, data[0]);
  pbl_uart_tx_done(&gd32->uart, 1U);
}

static void prv_tx_start(const struct pbl_uart *uart) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);

  pbl_modifyl(0U, USART_CTL0_TBEIE, gd32->base + USART_CTL0_OFFSET);
  prv_tx_next(gd32);
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  pbl_modifyl(USART_CTL0_TBEIE, 0U, prv_gd32(uart)->base + USART_CTL0_OFFSET);
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  const struct pbl_uart_gd32 *gd32 = prv_gd32(uart);

  // Reading the status then the data clears the receive flags, errors included
  (void)prv_getreg(gd32, USART_STAT0_OFFSET);
  (void)prv_getreg(gd32, USART_DATA_OFFSET);
  pbl_modifyl(0U, USART_CTL0_RBNEIE, gd32->base + USART_CTL0_OFFSET);

  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  pbl_modifyl(USART_CTL0_RBNEIE, 0U, prv_gd32(uart)->base + USART_CTL0_OFFSET);
}

void pbl_uart_gd32_irq_handler(const struct pbl_uart_gd32 *gd32) {
  uint32_t ctl0 = prv_getreg(gd32, USART_CTL0_OFFSET);
  uint32_t stat;
  uint8_t c;

  if ((ctl0 & USART_CTL0_TBEIE) != 0U) {
    prv_tx_next(gd32);
  }

  if ((ctl0 & USART_CTL0_RBNEIE) == 0U) {
    return;
  }

  // An overrun interrupts with the receive buffer, and clears as the data is read
  stat = prv_getreg(gd32, USART_STAT0_OFFSET);
  if ((stat & (USART_STAT0_RBNE | USART_STAT0_ORERR)) == 0U) {
    return;
  }

  c = (uint8_t)prv_getreg(gd32, USART_DATA_OFFSET);
  if ((stat & USART_STAT0_RBNE) != 0U) {
    (void)pbl_uart_receive(&gd32->uart, c);
  }
}

const struct pbl_uart_ops pbl_uart_gd32_ops = {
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

#include PBL_DT_INSTANCES(gd_gd32e507_usart)
