/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/uart/stm32.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/stm32h7_usart.h>

#define ICR_ERRORS (USART_ICR_PECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_ORECF)
#define ISR_ERRORS (USART_ISR_PE | USART_ISR_FE | USART_ISR_NE | USART_ISR_ORE)

static const struct pbl_uart_stm32 *prv_stm32(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_stm32, uart);
}

static inline uintptr_t prv_reg(const struct pbl_uart_stm32 *usart, uint32_t offset) {
  return usart->base + offset;
}

static inline uint32_t prv_getreg(const struct pbl_uart_stm32 *usart, uint32_t offset) {
  return pbl_readl(prv_reg(usart, offset));
}

static inline void prv_putreg(const struct pbl_uart_stm32 *usart, uint32_t offset, uint32_t value) {
  pbl_writel(value, prv_reg(usart, offset));
}

// A character going out keeps the CPU out of Stop, where the USART clock stops, until the line is
// idle: the transmission complete interrupt, or a flush, ends it
static void prv_tx_done(const struct pbl_uart_stm32 *usart) {
  pbl_irq_lock();

  if (usart->state->tx_pending) {
    pbl_modifyl(USART_CR1_TCIE, 0U, prv_reg(usart, STM32H7_USART_CR1_OFFSET));
    usart->state->tx_pending = false;
    pbl_idle_state_release(SOC_STM32_IDLE_STOP);
  }
  pbl_irq_unlock();
}

static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  if (!usart->state->tx_pending) {
    return;
  }

  while ((prv_getreg(usart, STM32H7_USART_ISR_OFFSET) & USART_ISR_TC) == 0U) {
  }
  prv_tx_done(usart);
}

static int prv_early_init(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  int ret;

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

  prv_putreg(usart, STM32H7_USART_CR1_OFFSET, 0U);
  prv_putreg(usart, STM32H7_USART_CR2_OFFSET, 0U);
  prv_putreg(usart, STM32H7_USART_CR3_OFFSET, 0U);
  prv_putreg(usart, STM32H7_USART_PRESC_OFFSET, 0U);

  return 0;
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  int ret;

  if ((usart->rx_dma != nullptr) != (usart->rx_buf != nullptr)) {
    return -EINVAL;
  }

  ret = prv_early_init(uart);
  if (ret != 0) {
    return ret;
  }

  if (usart->rx_dma != nullptr) {
#ifdef CONFIG_DMA
    const struct pbl_dma_slave_config cfg = {
      .src_addr = prv_reg(usart, STM32H7_USART_RDR_OFFSET),
      .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(usart->rx_dma, &cfg);
    if (ret != 0) {
      return ret;
    }
#else
    return -ENOTSUP;
#endif
  }

  pbl_irq_enable(usart->irq);

  return 0;
}

// Frame settings need the USART disabled
static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  uint32_t cr1 = 0U;
  uint32_t cr3 = 0U;
  uint64_t rate_mhz;
  uint32_t clk_hz;
  uint32_t brr;
  int ret;

  ret = pbl_clk_get_rate(&usart->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  clk_hz = (uint32_t)(rate_mhz / 1000U);
  brr = (clk_hz + cfg->baudrate / 2U) / cfg->baudrate;
  if (brr < USART_BRR_MIN || brr > USART_BRR_MAX) {
    return -ENOTSUP;
  }

  // Parity takes the ninth bit of the word
  switch (cfg->parity) {
    case PBL_UART_PARITY_NONE:
      break;
    case PBL_UART_PARITY_ODD:
      cr1 = USART_CR1_M0 | USART_CR1_PCE | USART_CR1_PS;
      break;
    case PBL_UART_PARITY_EVEN:
      cr1 = USART_CR1_M0 | USART_CR1_PCE;
      break;
    default:
      return -ENOTSUP;
  }

  switch (cfg->flow_ctrl) {
    case PBL_UART_FLOW_CTRL_NONE:
      break;
    case PBL_UART_FLOW_CTRL_RTS_CTS:
      cr3 = USART_CR3_RTSE | USART_CR3_CTSE;
      break;
    default:
      return -ENOTSUP;
  }

  prv_flush(uart);

  // The FIFOs are set up with the USART disabled; the transmit interrupt refills half of it
  cr1 |= USART_CR1_FIFOEN;
  cr3 |= PBL_FIELD_PREP(USART_CR3_TXFTCFG_MASK, USART_CR3_TXFTCFG_1_2);

  pbl_modifyl(USART_CR1_UE, 0U, prv_reg(usart, STM32H7_USART_CR1_OFFSET));
  pbl_modifyl(USART_CR1_M0 | USART_CR1_PCE | USART_CR1_PS | USART_CR1_FIFOEN, cr1,
              prv_reg(usart, STM32H7_USART_CR1_OFFSET));
  pbl_modifyl(USART_CR3_RTSE | USART_CR3_CTSE | USART_CR3_TXFTCFG_MASK, cr3,
              prv_reg(usart, STM32H7_USART_CR3_OFFSET));
  prv_putreg(usart, STM32H7_USART_BRR_OFFSET, brr);
  pbl_modifyl(0U, USART_CR1_TE | USART_CR1_RE | USART_CR1_UE,
              prv_reg(usart, STM32H7_USART_CR1_OFFSET));

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  while ((prv_getreg(usart, STM32H7_USART_ISR_OFFSET) & USART_ISR_TXE) == 0U) {
  }
  prv_putreg(usart, STM32H7_USART_TDR_OFFSET, c);

  pbl_irq_lock();
  if (!usart->state->tx_pending) {
    usart->state->tx_pending = true;
    pbl_idle_state_block(SOC_STM32_IDLE_STOP);
    pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, STM32H7_USART_CR1_OFFSET));
  }
  pbl_irq_unlock();
}

static void prv_tx_start(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  if (!usart->state->tx_pending) {
    usart->state->tx_pending = true;
    pbl_idle_state_block(SOC_STM32_IDLE_STOP);
  }
  pbl_modifyl(USART_CR1_TCIE, 0U, prv_reg(usart, STM32H7_USART_CR1_OFFSET));
  pbl_modifyl(0U, USART_CR3_TXFTIE, prv_reg(usart, STM32H7_USART_CR3_OFFSET));
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  pbl_modifyl(USART_CR3_TXFTIE, 0U, prv_reg(usart, STM32H7_USART_CR3_OFFSET));
  if (usart->state->tx_pending) {
    pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, STM32H7_USART_CR1_OFFSET));
  }
}

// Fills the FIFO; once the buffer is empty, the transmission complete interrupt ends the transfer
static void prv_tx_fill(const struct pbl_uart_stm32 *usart) {
  const uint8_t *data;
  size_t n;

  while ((prv_getreg(usart, STM32H7_USART_ISR_OFFSET) & USART_ISR_TXE) != 0U) {
    size_t i = 0U;

    n = pbl_uart_tx_claim(&usart->uart, &data);
    if (n == 0U) {
      pbl_modifyl(USART_CR3_TXFTIE, 0U, prv_reg(usart, STM32H7_USART_CR3_OFFSET));
      pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, STM32H7_USART_CR1_OFFSET));
      return;
    }

    while (i < n && (prv_getreg(usart, STM32H7_USART_ISR_OFFSET) & USART_ISR_TXE) != 0U) {
      prv_putreg(usart, STM32H7_USART_TDR_OFFSET, data[i]);
      i++;
    }
    pbl_uart_tx_done(&usart->uart, i);
  }
}

#ifdef CONFIG_DMA
// Hands over what the DMA wrote since the last drain
static void prv_dma_drain(const struct pbl_uart_stm32 *usart) {
  struct pbl_uart_stm32_state *state = usart->state;
  size_t residue;
  uint32_t head;

  pbl_irq_lock();

  if (!usart->uart.state->rx_enabled || pbl_dma_tx_status(usart->rx_dma, &residue) != 0) {
    pbl_irq_unlock();
    return;
  }

  head = (PBL_UART_STM32_RX_BUF_SIZE - residue) % PBL_UART_STM32_RX_BUF_SIZE;
  pbl_dcache_invalidate_range(usart->rx_buf, PBL_UART_STM32_RX_BUF_SIZE);

  while (state->rx_pos != head) {
    uint8_t c = usart->rx_buf[state->rx_pos];

    state->rx_pos = (state->rx_pos + 1U) % PBL_UART_STM32_RX_BUF_SIZE;
    if (!pbl_uart_receive(&usart->uart, c)) {
      break;
    }
  }

  pbl_irq_unlock();
}

static void prv_dma_callback(void *arg, int status) {
  prv_dma_drain(arg);
}
#endif

static int prv_rx_enable(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  uint32_t cr1 = USART_CR1_RXNEIE;

  prv_putreg(usart, STM32H7_USART_RQR_OFFSET, USART_RQR_RXFRQ);
  prv_putreg(usart, STM32H7_USART_ICR_OFFSET, ICR_ERRORS | USART_ICR_IDLECF);

#ifdef CONFIG_DMA
  if (usart->rx_dma != nullptr) {
    int ret;

    // The buffer is invalidated whole, so it must not share cache lines with anything else
    pbl_dcache_flush_invalidate_range(usart->rx_buf, PBL_UART_STM32_RX_BUF_SIZE);
    usart->state->rx_pos = 0U;

    ret = pbl_dma_prep_dma_cyclic(usart->rx_dma, usart->rx_buf, PBL_UART_STM32_RX_BUF_SIZE,
                                  PBL_UART_STM32_RX_BUF_SIZE / 2U, PBL_DMA_DEV_TO_MEM,
                                  prv_dma_callback, (void *)usart);
    if (ret != 0) {
      return ret;
    }

    pbl_modifyl(0U, USART_CR3_DMAR, prv_reg(usart, STM32H7_USART_CR3_OFFSET));
    cr1 = USART_CR1_IDLEIE;
  }
#endif

  pbl_modifyl(0U, cr1, prv_reg(usart, STM32H7_USART_CR1_OFFSET));

  // The USART does not receive in Stop
  pbl_idle_state_block(SOC_STM32_IDLE_STOP);

  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  pbl_modifyl(USART_CR1_RXNEIE | USART_CR1_IDLEIE, 0U, prv_reg(usart, STM32H7_USART_CR1_OFFSET));

#ifdef CONFIG_DMA
  if (usart->rx_dma != nullptr) {
    (void)pbl_dma_terminate(usart->rx_dma);
    pbl_modifyl(USART_CR3_DMAR, 0U, prv_reg(usart, STM32H7_USART_CR3_OFFSET));
  }
#endif

  pbl_idle_state_release(SOC_STM32_IDLE_STOP);
}

void pbl_uart_stm32_irq_handler(const struct pbl_uart_stm32 *usart) {
  uint32_t isr = prv_getreg(usart, STM32H7_USART_ISR_OFFSET);
  uint32_t cr1 = prv_getreg(usart, STM32H7_USART_CR1_OFFSET);
  uint32_t cr3 = prv_getreg(usart, STM32H7_USART_CR3_OFFSET);

#ifdef CONFIG_DMA
  if ((cr1 & USART_CR1_IDLEIE) != 0U && (isr & USART_ISR_IDLE) != 0U) {
    prv_putreg(usart, STM32H7_USART_ICR_OFFSET, ICR_ERRORS | USART_ICR_IDLECF);
    prv_dma_drain(usart);
  }
#endif

  if ((cr3 & USART_CR3_TXFTIE) != 0U && (isr & USART_ISR_TXFT) != 0U) {
    prv_tx_fill(usart);
  }

  if ((cr1 & USART_CR1_TCIE) != 0U && (isr & USART_ISR_TC) != 0U) {
    prv_tx_done(usart);
    pbl_uart_tx_idle(&usart->uart);
  }

  if ((cr1 & USART_CR1_RXNEIE) == 0U) {
    return;
  }

  // An overrun keeps the interrupt pending until cleared
  if ((isr & ISR_ERRORS) != 0U) {
    prv_putreg(usart, STM32H7_USART_ICR_OFFSET, ICR_ERRORS);
  }

  // The receive FIFO may hold several bytes
  while ((prv_getreg(usart, STM32H7_USART_ISR_OFFSET) & USART_ISR_RXNE) != 0U) {
    if (!pbl_uart_receive(&usart->uart, (uint8_t)prv_getreg(usart, STM32H7_USART_RDR_OFFSET))) {
      break;
    }
  }
}

const struct pbl_uart_ops pbl_uart_stm32_ops = {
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

#include PBL_DT_INSTANCES(st_stm32h7_uart)
