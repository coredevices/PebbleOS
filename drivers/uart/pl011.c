/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "pl011_regs.h"

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/reset.h>
#include <pbl/drivers/uart/pl011.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

static const struct pbl_uart_pl011 *prv_pl011(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_pl011, uart);
}

static inline uint32_t prv_getreg(const struct pbl_uart_pl011 *pl011, uint32_t offset) {
  return pbl_readl(pl011->base + offset);
}

static inline void prv_putreg(const struct pbl_uart_pl011 *pl011, uint32_t offset, uint32_t value) {
  pbl_writel(value, pl011->base + offset);
}

static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);

  while ((prv_getreg(pl011, PL011_UARTFR_OFFSET) & PL011_UARTFR_BUSY) != 0U) {
  }
}

static int prv_early_init(const struct pbl_uart *uart) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);
  int ret;

  ret = pbl_clk_init(&pl011->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&pl011->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_init(&pl011->rst);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_reset(&pl011->rst);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&pl011->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  prv_flush(uart);
  prv_putreg(pl011, PL011_UARTCR_OFFSET, 0U);
  prv_putreg(pl011, PL011_UARTIMSC_OFFSET, 0U);
  prv_putreg(pl011, PL011_UARTICR_OFFSET, PL011_UARTICR_ALL);

  return 0;
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);

  if (!uart->state->early) {
    int ret = prv_early_init(uart);

    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(pl011->irq);

  return 0;
}

static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);
  uint64_t clk_mhz;
  uint64_t clk_hz;
  uint64_t div;
  uint32_t ibrd;
  uint32_t fbrd;
  uint32_t lcr_h =
      PBL_FIELD_PREP(PL011_UARTLCR_H_WLEN_MASK, PL011_UARTLCR_H_WLEN_8) | PL011_UARTLCR_H_FEN;
  uint32_t cr = PL011_UARTCR_UARTEN | PL011_UARTCR_TXE | PL011_UARTCR_RXE;
  int ret;

  ret = pbl_clk_get_rate(&pl011->clk, &clk_mhz);
  if (ret != 0) {
    return ret;
  }

  clk_hz = clk_mhz / PBL_MILLIHZ_PER_HZ;
  if (clk_hz == 0U || cfg->baudrate == 0U) {
    return -EINVAL;
  }

  div = ((8ULL * clk_hz) / cfg->baudrate) + 1ULL;
  ibrd = (uint32_t)(div >> 7);
  fbrd = (uint32_t)((div >> 1) & 0x3fU);
  if (ibrd == 0U || ibrd > 0xffffU || (ibrd == 0xffffU && fbrd != 0U)) {
    return -ENOTSUP;
  }

  switch (cfg->parity) {
    case PBL_UART_PARITY_NONE:
      break;
    case PBL_UART_PARITY_ODD:
      lcr_h |= PL011_UARTLCR_H_PEN;
      break;
    case PBL_UART_PARITY_EVEN:
      lcr_h |= PL011_UARTLCR_H_PEN | PL011_UARTLCR_H_EPS;
      break;
    default:
      return -ENOTSUP;
  }

  switch (cfg->flow_ctrl) {
    case PBL_UART_FLOW_CTRL_NONE:
      break;
    case PBL_UART_FLOW_CTRL_RTS_CTS:
      cr |= PL011_UARTCR_RTSEN | PL011_UARTCR_CTSEN;
      break;
    default:
      return -ENOTSUP;
  }

  prv_flush(uart);
  prv_putreg(pl011, PL011_UARTCR_OFFSET, 0U);
  prv_putreg(pl011, PL011_UARTIBRD_OFFSET, ibrd);
  prv_putreg(pl011, PL011_UARTFBRD_OFFSET, fbrd);
  // LCR_H write latches IBRD and FBRD into the baud rate generator
  prv_putreg(pl011, PL011_UARTLCR_H_OFFSET, lcr_h);
  prv_putreg(pl011, PL011_UARTCR_OFFSET, cr);

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);

  while ((prv_getreg(pl011, PL011_UARTFR_OFFSET) & PL011_UARTFR_TXFF) != 0U) {
  }
  prv_putreg(pl011, PL011_UARTDR_OFFSET, c);
}

// Fills the FIFO. The transmit interrupt is raised as the FIFO drains past its threshold, so it
// only follows a FIFO left full: once the buffer is empty there is nothing left to wait for.
static void prv_tx_fill(const struct pbl_uart_pl011 *pl011) {
  const uint8_t *data;
  size_t n;
  size_t i;

  while ((n = pbl_uart_tx_claim(&pl011->uart, &data)) > 0U) {
    for (i = 0U; i < n && (prv_getreg(pl011, PL011_UARTFR_OFFSET) & PL011_UARTFR_TXFF) == 0U; i++) {
      prv_putreg(pl011, PL011_UARTDR_OFFSET, data[i]);
    }
    pbl_uart_tx_done(&pl011->uart, i);

    if (i < n) {
      pbl_modifyl(0U, PL011_UARTIMSC_TXIM, pl011->base + PL011_UARTIMSC_OFFSET);
      return;
    }
  }

  pbl_modifyl(PL011_UARTIMSC_TXIM, 0U, pl011->base + PL011_UARTIMSC_OFFSET);
  pbl_uart_tx_idle(&pl011->uart);
}

static void prv_tx_start(const struct pbl_uart *uart) {
  prv_tx_fill(prv_pl011(uart));
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  pbl_modifyl(PL011_UARTIMSC_TXIM, 0U, prv_pl011(uart)->base + PL011_UARTIMSC_OFFSET);
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);

  while ((prv_getreg(pl011, PL011_UARTFR_OFFSET) & PL011_UARTFR_RXFE) == 0U) {
    (void)prv_getreg(pl011, PL011_UARTDR_OFFSET);
  }

  // A transmit interrupt may be pending
  prv_putreg(pl011, PL011_UARTECR_OFFSET, 0U);
  prv_putreg(pl011, PL011_UARTICR_OFFSET, PL011_UARTICR_ALL & ~PL011_UARTICR_TXIC);
  pbl_modifyl(0U, PL011_UARTIMSC_RXIM | PL011_UARTIMSC_RTIM, pl011->base + PL011_UARTIMSC_OFFSET);

  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  const struct pbl_uart_pl011 *pl011 = prv_pl011(uart);

  pbl_modifyl(PL011_UARTIMSC_RXIM | PL011_UARTIMSC_RTIM, 0U, pl011->base + PL011_UARTIMSC_OFFSET);
}

void pbl_uart_pl011_irq_handler(const struct pbl_uart_pl011 *pl011) {
  uint32_t mis = prv_getreg(pl011, PL011_UARTMIS_OFFSET);

  if (mis == 0U) {
    return;
  }

  prv_putreg(pl011, PL011_UARTICR_OFFSET, mis);

  if ((prv_getreg(pl011, PL011_UARTIMSC_OFFSET) & PL011_UARTIMSC_TXIM) != 0U) {
    prv_tx_fill(pl011);
  }

  while (pl011->uart.state->rx_enabled &&
         (prv_getreg(pl011, PL011_UARTFR_OFFSET) & PL011_UARTFR_RXFE) == 0U) {
    uint8_t c =
        (uint8_t)PBL_FIELD_GET(PL011_UARTDR_DATA_MASK, prv_getreg(pl011, PL011_UARTDR_OFFSET));

    if (!pbl_uart_receive(&pl011->uart, c)) {
      break;
    }
  }
}

const struct pbl_uart_ops pbl_uart_pl011_ops = {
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

#include PBL_DT_INSTANCES(arm_pl011)
