/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/uart/sf32lb.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_usart.h>

// The USART kernel clock is always 48 MHz on the SF32LB52

#define ICR_ERRORS (UART_ICR_PECF | UART_ICR_FECF | UART_ICR_NCF | UART_ICR_ORECF)

static const struct pbl_uart_sf32lb *prv_sf32lb(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_sf32lb, uart);
}

static inline uintptr_t prv_reg(const struct pbl_uart_sf32lb *usart, uint32_t offset) {
  return usart->base + offset;
}

static inline uint32_t prv_getreg(const struct pbl_uart_sf32lb *usart, uint32_t offset) {
  return pbl_readl(prv_reg(usart, offset));
}

static inline void prv_putreg(const struct pbl_uart_sf32lb *usart, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, prv_reg(usart, offset));
}

// Ends a transfer from the transmit buffer
static void prv_tx_end(const struct pbl_uart_sf32lb *usart) {
  pbl_irq_lock();

  usart->state->tx_pending = false;
  if (usart->state->tx_busy) {
    pbl_modifyl(UART_CR1_TCIE, 0U, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));
    usart->state->tx_busy = false;
    pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPSLEEP);
  }

  pbl_irq_unlock();
}

// TC reads clear after power-on until a byte has been sent
static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);

  if (!usart->state->tx_pending) {
    return;
  }

  while ((prv_getreg(usart, SF32LB52_USART_ISR_OFFSET) & UART_ISR_TC) == 0U) {
  }
  prv_tx_end(usart);
}

static int prv_early_init(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);
  int ret;

  if ((usart->rx_dma != nullptr) != (usart->rx_buf != nullptr)) {
    return -EINVAL;
  }

  ret = pbl_clk_init(&usart->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&usart->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&usart->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  prv_flush(uart);

  prv_putreg(usart, SF32LB52_USART_CR1_OFFSET, 0U);
  prv_putreg(usart, SF32LB52_USART_CR2_OFFSET, 0U);
  prv_putreg(usart, SF32LB52_USART_CR3_OFFSET, 0U);
  // The receiver stays on, the SoC serial debug port listens through it
  prv_putreg(usart, SF32LB52_USART_CR1_OFFSET, UART_CR1_TE | UART_CR1_RE | UART_CR1_UE);

  return 0;
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);
  int ret;

  ret = prv_early_init(uart);
  if (ret != 0) {
    return ret;
  }

  if (usart->rx_dma != nullptr) {
    const struct pbl_dma_slave_config cfg = {
      .src_addr = prv_reg(usart, SF32LB52_USART_RDR_OFFSET),
      .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(usart->rx_dma, &cfg);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(usart->irq);

  return 0;
}

// Frame settings need the USART disabled, the baud rate only takes once it is enabled
static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);
  uint32_t cr1 = PBL_FIELD_PREP(UART_CR1_M_MASK, UART_CR1_M_8BIT);
  uint32_t cr3 = 0U;
  uint32_t smplini = UART_MISCR_SMPLINI_16X;
  uint64_t rate_mhz;
  uint32_t clk_hz;
  uint32_t brr;
  int ret;

  ret = pbl_clk_get_rate(&usart->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  clk_hz = (uint32_t)(rate_mhz / 1000U);
  brr = clk_hz / cfg->baudrate;

  switch (cfg->parity) {
    case PBL_UART_PARITY_NONE:
      break;
    case PBL_UART_PARITY_ODD:
      cr1 = PBL_FIELD_PREP(UART_CR1_M_MASK, UART_CR1_M_9BIT) | UART_CR1_PCE | UART_CR1_PS;
      break;
    case PBL_UART_PARITY_EVEN:
      cr1 = PBL_FIELD_PREP(UART_CR1_M_MASK, UART_CR1_M_9BIT) | UART_CR1_PCE;
      break;
    default:
      return -ENOTSUP;
  }

  switch (cfg->flow_ctrl) {
    case PBL_UART_FLOW_CTRL_NONE:
      break;
    case PBL_UART_FLOW_CTRL_RTS_CTS:
      cr3 = UART_CR3_RTSE | UART_CR3_CTSE;
      break;
    default:
      return -ENOTSUP;
  }

  if (brr < USART_BRR_MIN) {
    brr = (2U * clk_hz) / cfg->baudrate;
    cr1 |= UART_CR1_OVER8;
    smplini = UART_MISCR_SMPLINI_8X;
  }

  if (brr < USART_BRR_MIN) {
    return -ENOTSUP;
  }

  prv_flush(uart);

  pbl_modifyl(UART_CR1_UE, 0U, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));
  pbl_modifyl(UART_CR1_M_MASK | UART_CR1_PCE | UART_CR1_PS | UART_CR1_OVER8, cr1,
              prv_reg(usart, SF32LB52_USART_CR1_OFFSET));
  pbl_modifyl(UART_CR3_RTSE | UART_CR3_CTSE, cr3, prv_reg(usart, SF32LB52_USART_CR3_OFFSET));
  pbl_modifyl(0U, UART_CR1_UE, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));

  pbl_modifyl(UART_MISCR_SMPLINI_MASK, PBL_FIELD_PREP(UART_MISCR_SMPLINI_MASK, smplini),
              prv_reg(usart, SF32LB52_USART_MISCR_OFFSET));
  prv_putreg(usart, SF32LB52_USART_BRR_OFFSET, brr);

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);

  while ((prv_getreg(usart, SF32LB52_USART_ISR_OFFSET) & UART_ISR_TXE) == 0U) {
  }
  prv_putreg(usart, SF32LB52_USART_TDR_OFFSET, c);
  usart->state->tx_pending = true;
}

// The USART does not send in deep sleep
static void prv_tx_start(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);

  if (!usart->state->tx_busy) {
    usart->state->tx_busy = true;
    pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPSLEEP);
  }
  pbl_modifyl(UART_CR1_TCIE, UART_CR1_TXEIE, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);

  pbl_modifyl(UART_CR1_TXEIE, usart->state->tx_busy ? UART_CR1_TCIE : 0U,
              prv_reg(usart, SF32LB52_USART_CR1_OFFSET));
}

// Once the buffer is empty, the transmission complete interrupt ends the transfer
static void prv_tx_fill(const struct pbl_uart_sf32lb *usart) {
  const uint8_t *data;

  if (pbl_uart_tx_claim(&usart->uart, &data) == 0U) {
    pbl_modifyl(UART_CR1_TXEIE, UART_CR1_TCIE, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));
    return;
  }

  prv_putreg(usart, SF32LB52_USART_TDR_OFFSET, data[0]);
  usart->state->tx_pending = true;
  pbl_uart_tx_done(&usart->uart, 1U);
}

static void prv_dma_drain(const struct pbl_uart_sf32lb *usart) {
  struct pbl_uart_sf32lb_state *state = usart->state;
  size_t residue;
  uint32_t head;

  pbl_irq_lock();

  if (!usart->uart.state->rx_enabled || pbl_dma_tx_status(usart->rx_dma, &residue) != 0) {
    pbl_irq_unlock();
    return;
  }

  head = (PBL_UART_SF32LB_RX_BUF_SIZE - residue) % PBL_UART_SF32LB_RX_BUF_SIZE;
  pbl_dcache_invalidate_range(usart->rx_buf, PBL_UART_SF32LB_RX_BUF_SIZE);

  while (state->rx_pos != head) {
    uint8_t c = usart->rx_buf[state->rx_pos];

    state->rx_pos = (state->rx_pos + 1U) % PBL_UART_SF32LB_RX_BUF_SIZE;
    if (!pbl_uart_receive(&usart->uart, c)) {
      break;
    }
  }

  pbl_irq_unlock();
}

static void prv_dma_callback(void *arg, int status) {
  prv_dma_drain(arg);
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);
  uint32_t cr1 = UART_CR1_RXNEIE;
  int ret;

  (void)prv_getreg(usart, SF32LB52_USART_RDR_OFFSET);
  prv_putreg(usart, SF32LB52_USART_ICR_OFFSET, ICR_ERRORS | UART_ICR_IDLECF);

  if (usart->rx_dma != nullptr) {
    // The buffer is invalidated whole, so it must not share cache lines with anything else
    pbl_dcache_flush_invalidate_range(usart->rx_buf, PBL_UART_SF32LB_RX_BUF_SIZE);
    usart->state->rx_pos = 0U;

    ret = pbl_dma_prep_dma_cyclic(usart->rx_dma, usart->rx_buf, PBL_UART_SF32LB_RX_BUF_SIZE,
                                  PBL_UART_SF32LB_RX_BUF_SIZE / 2U, PBL_DMA_DEV_TO_MEM,
                                  prv_dma_callback, (void *)usart);
    if (ret != 0) {
      return ret;
    }

    pbl_modifyl(0U, UART_CR3_DMAR, prv_reg(usart, SF32LB52_USART_CR3_OFFSET));
    cr1 = UART_CR1_IDLEIE;
  }

  pbl_modifyl(0U, cr1, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));

  // The USART does not receive in deep sleep
  pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPSLEEP);

  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  const struct pbl_uart_sf32lb *usart = prv_sf32lb(uart);

  pbl_modifyl(UART_CR1_RXNEIE | UART_CR1_IDLEIE, 0U, prv_reg(usart, SF32LB52_USART_CR1_OFFSET));

  if (usart->rx_dma != nullptr) {
    (void)pbl_dma_terminate(usart->rx_dma);
    pbl_modifyl(UART_CR3_DMAR, 0U, prv_reg(usart, SF32LB52_USART_CR3_OFFSET));
  }

  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPSLEEP);
}

void pbl_uart_sf32lb_irq_handler(const struct pbl_uart_sf32lb *usart) {
  uint32_t isr = prv_getreg(usart, SF32LB52_USART_ISR_OFFSET);
  uint32_t cr1 = prv_getreg(usart, SF32LB52_USART_CR1_OFFSET);

  if ((cr1 & UART_CR1_IDLEIE) != 0U && (isr & UART_ISR_IDLE) != 0U) {
    prv_putreg(usart, SF32LB52_USART_ICR_OFFSET, ICR_ERRORS | UART_ICR_IDLECF);
    prv_dma_drain(usart);
  }

  if ((cr1 & UART_CR1_TXEIE) != 0U && (isr & UART_ISR_TXE) != 0U) {
    prv_tx_fill(usart);
  }

  if ((cr1 & UART_CR1_TCIE) != 0U && (isr & UART_ISR_TC) != 0U) {
    prv_tx_end(usart);
    pbl_uart_tx_idle(&usart->uart);
  }

  if ((cr1 & UART_CR1_RXNEIE) != 0U && (isr & (UART_ISR_RXNE | UART_ISR_ORE)) != 0U) {
    uint8_t c = PBL_FIELD_GET(USART_RDR_MASK, prv_getreg(usart, SF32LB52_USART_RDR_OFFSET));

    prv_putreg(usart, SF32LB52_USART_ICR_OFFSET, ICR_ERRORS);
    if ((isr & UART_ISR_RXNE) != 0U) {
      (void)pbl_uart_receive(&usart->uart, c);
    }
  }
}

const struct pbl_uart_ops pbl_uart_sf32lb_ops = {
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

#include PBL_DT_INSTANCES(sifli_sf32lb52_usart)
