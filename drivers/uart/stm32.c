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

#include <hardware/stm32f4_usart.h>
#include <hardware/stm32h7_usart.h>

#define ICR_ERRORS (USART_ICR_PECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_ORECF)
#define ISR_ERRORS (USART_ISR_PE | USART_ISR_FE | USART_ISR_NE | USART_ISR_ORE)

// Register not in the layout
#define UNDEF_REG 0xffU

struct pbl_uart_stm32_regs {
  uint8_t cr1;
  uint8_t cr2;
  uint8_t cr3;
  uint8_t brr;
  uint8_t isr;
  uint8_t icr;
  uint8_t rqr;
  uint8_t rdr;
  uint8_t tdr;
  uint8_t presc;
  uint32_t cr1_ue;
  bool has_fifo;
  // An LPUART, whose divider is of 256 times its clock
  bool lpuart;
};

// Status in SR, read then DR read to clear its flags, and both data directions in DR; no FIFOs
const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_f4 = {
  .cr1 = STM32F4_USART_CR1_OFFSET,
  .cr2 = STM32F4_USART_CR2_OFFSET,
  .cr3 = STM32F4_USART_CR3_OFFSET,
  .brr = STM32F4_USART_BRR_OFFSET,
  .isr = STM32F4_USART_SR_OFFSET,
  .icr = UNDEF_REG,
  .rqr = UNDEF_REG,
  .rdr = STM32F4_USART_DR_OFFSET,
  .tdr = STM32F4_USART_DR_OFFSET,
  .presc = UNDEF_REG,
  .cr1_ue = STM32F4_USART_CR1_UE,
  .has_fifo = false,
};

// The layout of the STM32H7 without FIFOs nor prescaler
#define REGS_F7                                                     \
  .cr1 = STM32H7_USART_CR1_OFFSET, .cr2 = STM32H7_USART_CR2_OFFSET, \
  .cr3 = STM32H7_USART_CR3_OFFSET, .brr = STM32H7_USART_BRR_OFFSET, \
  .isr = STM32H7_USART_ISR_OFFSET, .icr = STM32H7_USART_ICR_OFFSET, \
  .rqr = STM32H7_USART_RQR_OFFSET, .rdr = STM32H7_USART_RDR_OFFSET, \
  .tdr = STM32H7_USART_TDR_OFFSET, .presc = UNDEF_REG, .cr1_ue = USART_CR1_UE, .has_fifo = false

const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_f7 = {
  REGS_F7,
};

const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_lpuart = {
  REGS_F7,
  .lpuart = true,
};

const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_h7 = {
  .cr1 = STM32H7_USART_CR1_OFFSET,
  .cr2 = STM32H7_USART_CR2_OFFSET,
  .cr3 = STM32H7_USART_CR3_OFFSET,
  .brr = STM32H7_USART_BRR_OFFSET,
  .isr = STM32H7_USART_ISR_OFFSET,
  .icr = STM32H7_USART_ICR_OFFSET,
  .rqr = STM32H7_USART_RQR_OFFSET,
  .rdr = STM32H7_USART_RDR_OFFSET,
  .tdr = STM32H7_USART_TDR_OFFSET,
  .presc = STM32H7_USART_PRESC_OFFSET,
  .cr1_ue = USART_CR1_UE,
  .has_fifo = true,
};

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

// Clears flags of the status just read
static void prv_clear(const struct pbl_uart_stm32 *usart, uint32_t icr) {
  if (usart->regs->icr != UNDEF_REG) {
    prv_putreg(usart, usart->regs->icr, icr);
  } else {
    (void)prv_getreg(usart, usart->regs->rdr);
  }
}

// The transmit interrupt: the FIFO threshold, or the empty data register without FIFOs
static void prv_tx_irq(const struct pbl_uart_stm32 *usart, bool on) {
  uint32_t offset = usart->regs->has_fifo ? usart->regs->cr3 : usart->regs->cr1;
  uint32_t bit = usart->regs->has_fifo ? USART_CR3_TXFTIE : STM32F4_USART_CR1_TXEIE;

  pbl_modifyl(on ? 0U : bit, on ? bit : 0U, prv_reg(usart, offset));
}

static bool prv_tx_irq_pending(const struct pbl_uart_stm32 *usart, uint32_t isr, uint32_t cr1,
                               uint32_t cr3) {
  if (usart->regs->has_fifo) {
    return (cr3 & USART_CR3_TXFTIE) != 0U && (isr & USART_ISR_TXFT) != 0U;
  }

  return (cr1 & STM32F4_USART_CR1_TXEIE) != 0U && (isr & USART_ISR_TXE) != 0U;
}

// A character going out keeps the CPU out of Stop, where the USART clock stops, until the line is
// idle: the transmission complete interrupt, or a flush, ends it
static void prv_tx_done(const struct pbl_uart_stm32 *usart) {
  pbl_irq_lock();

  if (usart->state->tx_pending) {
    pbl_modifyl(USART_CR1_TCIE, 0U, prv_reg(usart, usart->regs->cr1));
    usart->state->tx_pending = false;
    pbl_idle_state_release(SOC_STM32_IDLE_STOP);
  }
  pbl_irq_unlock();
}

#ifdef CONFIG_DMA
// The DMA writes the data register without reading the status first, which leaves TC set
static void prv_clear_tc(const struct pbl_uart_stm32 *usart) {
  if (usart->regs->icr != UNDEF_REG) {
    prv_putreg(usart, usart->regs->icr, USART_ICR_TCCF);
  } else {
    prv_putreg(usart, usart->regs->isr, ~USART_ISR_TC);
  }
}

static void prv_tx_dma_callback(void *arg, int status);

// Sends the next contiguous part of the buffer; once it is empty, the transmission complete
// interrupt ends the transfer
static void prv_tx_dma_next(const struct pbl_uart_stm32 *usart) {
  const uint8_t *data;
  size_t n;

  n = pbl_uart_tx_claim(&usart->uart, &data);
  usart->state->tx_dma_len = 0U;
  if (n == 0U) {
    pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, usart->regs->cr1));
    return;
  }

  pbl_dcache_flush_range(data, n);
  prv_clear_tc(usart);
  if (pbl_dma_prep_slave_single(usart->tx_dma, (void *)data, n, PBL_DMA_MEM_TO_DEV,
                                prv_tx_dma_callback, (void *)usart) != 0) {
    prv_tx_irq(usart, true);
    return;
  }

  usart->state->tx_dma_len = n;
}

// Accounts for what the transfer sent, from what it has left
static void prv_tx_dma_account(const struct pbl_uart_stm32 *usart) {
  size_t residue = usart->state->tx_dma_len;

  (void)pbl_dma_tx_status(usart->tx_dma, &residue);
  pbl_uart_tx_done(&usart->uart, usart->state->tx_dma_len - residue);
  usart->state->tx_dma_len = 0U;
}

static void prv_tx_dma_callback(void *arg, int status) {
  const struct pbl_uart_stm32 *usart = arg;

  pbl_irq_lock();
  if (usart->state->tx_dma_len != 0U) {
    prv_tx_dma_account(usart);
    prv_tx_dma_next(usart);
  }
  pbl_irq_unlock();
}
#endif

static void prv_flush(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  if (!usart->state->tx_pending) {
    return;
  }

  while ((prv_getreg(usart, usart->regs->isr) & USART_ISR_TC) == 0U) {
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

  prv_putreg(usart, usart->regs->cr1, 0U);
  prv_putreg(usart, usart->regs->cr2, 0U);
  prv_putreg(usart, usart->regs->cr3, 0U);
  if (usart->regs->presc != UNDEF_REG) {
    prv_putreg(usart, usart->regs->presc, 0U);
  }

  return 0;
}

static bool prv_has_wake(const struct pbl_uart_stm32 *usart) {
  return usart->wake != nullptr && pbl_irq_spec_is_connected(usart->wake);
}

static void prv_wake_isr(void *arg) {
  const struct pbl_uart_stm32 *usart = arg;

  (void)pbl_intc_disable(usart->wake);
  pbl_uart_wake(&usart->uart);
}

static int prv_init(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  int ret;

  if ((usart->rx_dma != nullptr) != (usart->rx_buf != nullptr)) {
    return -EINVAL;
  }

#ifndef CONFIG_DMA
  if (usart->rx_dma != nullptr || usart->tx_dma != nullptr) {
    return -ENOTSUP;
  }
#endif

  ret = prv_early_init(uart);
  if (ret != 0) {
    return ret;
  }

#ifdef CONFIG_DMA
  if (usart->rx_dma != nullptr) {
    const struct pbl_dma_slave_config cfg = {
      .src_addr = prv_reg(usart, usart->regs->rdr),
      .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(usart->rx_dma, &cfg);
    if (ret != 0) {
      return ret;
    }
  }

  // Requests are only served while a transfer runs, so the request stays enabled
  if (usart->tx_dma != nullptr) {
    const struct pbl_dma_slave_config cfg = {
      .dst_addr = prv_reg(usart, usart->regs->tdr),
      .dst_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
    };

    ret = pbl_dma_slave_config(usart->tx_dma, &cfg);
    if (ret != 0) {
      return ret;
    }

    pbl_modifyl(0U, USART_CR3_DMAT, prv_reg(usart, usart->regs->cr3));
  }
#endif

  if (prv_has_wake(usart)) {
    ret = pbl_intc_request(usart->wake, prv_wake_isr, (void *)usart);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_enable(usart->irq);

  return 0;
}

// Frame settings need the USART disabled
static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  uint32_t cr1 = 0U;
  uint32_t cr3 = 0U;
  uint32_t cr1_mask = USART_CR1_M0 | USART_CR1_PCE | USART_CR1_PS;
  uint32_t cr3_mask = USART_CR3_RTSE | USART_CR3_CTSE;
  uint64_t rate_mhz;
  uint32_t clk_hz;
  uint32_t brr;
  int ret;

  ret = pbl_clk_get_rate(&usart->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  clk_hz = (uint32_t)(rate_mhz / 1000U);
  if (usart->regs->lpuart) {
    brr = (uint32_t)(((uint64_t)clk_hz * LPUART_BRR_MUL + cfg->baudrate / 2U) / cfg->baudrate);
    if (brr < LPUART_BRR_MIN || brr > LPUART_BRR_MAX) {
      return -ENOTSUP;
    }
  } else {
    brr = (clk_hz + cfg->baudrate / 2U) / cfg->baudrate;
    if (brr < USART_BRR_MIN || brr > USART_BRR_MAX) {
      return -ENOTSUP;
    }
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
  if (usart->regs->has_fifo) {
    cr1 |= USART_CR1_FIFOEN;
    cr3 |= PBL_FIELD_PREP(USART_CR3_TXFTCFG_MASK, USART_CR3_TXFTCFG_1_2);
    cr1_mask |= USART_CR1_FIFOEN;
    cr3_mask |= USART_CR3_TXFTCFG_MASK;
  }

  pbl_modifyl(usart->regs->cr1_ue, 0U, prv_reg(usart, usart->regs->cr1));
  pbl_modifyl(cr1_mask, cr1, prv_reg(usart, usart->regs->cr1));
  pbl_modifyl(cr3_mask, cr3, prv_reg(usart, usart->regs->cr3));
  prv_putreg(usart, usart->regs->brr, brr);
  pbl_modifyl(0U, USART_CR1_TE | USART_CR1_RE | usart->regs->cr1_ue,
              prv_reg(usart, usart->regs->cr1));

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  while ((prv_getreg(usart, usart->regs->isr) & USART_ISR_TXE) == 0U) {
  }
  prv_putreg(usart, usart->regs->tdr, c);

  pbl_irq_lock();
  if (!usart->state->tx_pending) {
    usart->state->tx_pending = true;
    pbl_idle_state_block(SOC_STM32_IDLE_STOP);
    pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, usart->regs->cr1));
  }
  pbl_irq_unlock();
}

static void prv_tx_start(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  if (!usart->state->tx_pending) {
    usart->state->tx_pending = true;
    pbl_idle_state_block(SOC_STM32_IDLE_STOP);
  }
  pbl_modifyl(USART_CR1_TCIE, 0U, prv_reg(usart, usart->regs->cr1));

#ifdef CONFIG_DMA
  if (usart->tx_dma != nullptr) {
    if (usart->state->tx_dma_len == 0U) {
      prv_tx_dma_next(usart);
    }
    return;
  }
#endif

  prv_tx_irq(usart, true);
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  prv_tx_irq(usart, false);

#ifdef CONFIG_DMA
  if (usart->tx_dma != nullptr && usart->state->tx_dma_len != 0U) {
    (void)pbl_dma_terminate(usart->tx_dma);
    prv_tx_dma_account(usart);
  }
#endif

  if (usart->state->tx_pending) {
    pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, usart->regs->cr1));
  }
}

// Fills the FIFO; once the buffer is empty, the transmission complete interrupt ends the transfer
static void prv_tx_fill(const struct pbl_uart_stm32 *usart) {
  const uint8_t *data;
  size_t n;

  while ((prv_getreg(usart, usart->regs->isr) & USART_ISR_TXE) != 0U) {
    size_t i = 0U;

    n = pbl_uart_tx_claim(&usart->uart, &data);
    if (n == 0U) {
      prv_tx_irq(usart, false);
      pbl_modifyl(0U, USART_CR1_TCIE, prv_reg(usart, usart->regs->cr1));
      return;
    }

    while (i < n && (prv_getreg(usart, usart->regs->isr) & USART_ISR_TXE) != 0U) {
      prv_putreg(usart, usart->regs->tdr, data[i]);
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

#ifdef CONFIG_DMA
// Bytes the DMA wrote that were not handed over yet
static bool prv_dma_pending(const struct pbl_uart_stm32 *usart) {
  size_t residue;

  if (pbl_dma_tx_status(usart->rx_dma, &residue) != 0) {
    return false;
  }

  return (PBL_UART_STM32_RX_BUF_SIZE - residue) % PBL_UART_STM32_RX_BUF_SIZE !=
         usart->state->rx_pos;
}
#endif

// A received byte not handed over yet, in the data register or the DMA ring
static bool prv_rx_pending(const struct pbl_uart_stm32 *usart) {
  if ((prv_getreg(usart, usart->regs->isr) & USART_ISR_RXNE) != 0U) {
    return true;
  }

#ifdef CONFIG_DMA
  if (usart->rx_dma != nullptr) {
    return prv_dma_pending(usart);
  }
#endif

  return false;
}

// Starts receiving, dropping what was received before with @p discard. Without it, a byte waiting
// in the data register is kept for receiving, as reading it to clear the flags would lose it.
static int prv_rx_start(const struct pbl_uart *uart, bool discard) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  uint32_t cr1 = USART_CR1_RXNEIE;
  uint32_t isr;

  if (discard && usart->regs->rqr != UNDEF_REG) {
    prv_putreg(usart, usart->regs->rqr, USART_RQR_RXFRQ);
  }
  isr = prv_getreg(usart, usart->regs->isr);
  if (discard || usart->regs->icr != UNDEF_REG || (isr & USART_ISR_RXNE) == 0U) {
    prv_clear(usart, ICR_ERRORS | USART_ICR_IDLECF);
  }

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

    pbl_modifyl(0U, USART_CR3_DMAR, prv_reg(usart, usart->regs->cr3));
    cr1 = USART_CR1_IDLEIE;
  }
#endif

  pbl_modifyl(0U, cr1, prv_reg(usart, usart->regs->cr1));

  // The USART does not receive in Stop
  pbl_idle_state_block(SOC_STM32_IDLE_STOP);

  return 0;
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  return prv_rx_start(uart, true);
}

static void prv_rx_disable(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);

  pbl_modifyl(USART_CR1_RXNEIE | USART_CR1_IDLEIE, 0U, prv_reg(usart, usart->regs->cr1));

#ifdef CONFIG_DMA
  if (usart->rx_dma != nullptr) {
    (void)pbl_dma_terminate(usart->rx_dma);
    pbl_modifyl(USART_CR3_DMAR, 0U, prv_reg(usart, usart->regs->cr3));
  }
#endif

  pbl_idle_state_release(SOC_STM32_IDLE_STOP);
}

// RTS goes high with the idle pins, so the peer holds what it sends and signals on CTS instead
static int prv_rx_suspend(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  int ret;

  if (!prv_has_wake(usart) || !pbl_pinctrl_has_state(&usart->pinctrl, PBL_PINCTRL_STATE_IDLE)) {
    return -ENOTSUP;
  }

  // CTS edges while the link was awake are not wake requests
  ret = pbl_intc_clear_pending(usart->wake);
  if (ret != 0 && ret != -ENOTSUP) {
    return ret;
  }

  ret = pbl_intc_enable(usart->wake);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&usart->pinctrl, PBL_PINCTRL_STATE_IDLE);
  if (ret != 0) {
    (void)pbl_intc_disable(usart->wake);
    return ret;
  }

  // Bytes that came in before RTS went high are the peer's, which receiving takes first
  if (prv_rx_pending(usart)) {
    (void)pbl_pinctrl_select_state(&usart->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    (void)pbl_intc_disable(usart->wake);
    return -EBUSY;
  }

  prv_rx_disable(uart);

#ifdef CONFIG_DMA
  // The ring starts over on resume: a byte the DMA took since the check is handed over, and
  // receiving goes on for what follows it
  if (usart->rx_dma != nullptr && prv_dma_pending(usart)) {
    prv_dma_drain(usart);
    ret = prv_rx_start(uart, false);
    (void)pbl_pinctrl_select_state(&usart->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    (void)pbl_intc_disable(usart->wake);
    return ret != 0 ? ret : -EBUSY;
  }
#endif

  return 0;
}

static int prv_rx_resume(const struct pbl_uart *uart) {
  const struct pbl_uart_stm32 *usart = prv_stm32(uart);
  int ret;

  (void)pbl_intc_disable(usart->wake);

  ret = prv_rx_start(uart, false);
  if (ret != 0) {
    return ret;
  }

  return pbl_pinctrl_select_state(&usart->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

void pbl_uart_stm32_irq_handler(const struct pbl_uart_stm32 *usart) {
  uint32_t isr = prv_getreg(usart, usart->regs->isr);
  uint32_t cr1 = prv_getreg(usart, usart->regs->cr1);
  uint32_t cr3 = prv_getreg(usart, usart->regs->cr3);

#ifdef CONFIG_DMA
  if ((cr1 & USART_CR1_IDLEIE) != 0U && (isr & USART_ISR_IDLE) != 0U) {
    prv_clear(usart, ICR_ERRORS | USART_ICR_IDLECF);
    prv_dma_drain(usart);
  }
#endif

  if (prv_tx_irq_pending(usart, isr, cr1, cr3)) {
    prv_tx_fill(usart);
  }

  if ((cr1 & USART_CR1_TCIE) != 0U && (isr & USART_ISR_TC) != 0U) {
    prv_tx_done(usart);
    pbl_uart_tx_idle(&usart->uart);
  }

  if ((cr1 & USART_CR1_RXNEIE) == 0U) {
    return;
  }

  // An overrun keeps the interrupt pending until cleared, which reading the data does without ICR
  if ((isr & ISR_ERRORS) != 0U && ((isr & USART_ISR_RXNE) == 0U || usart->regs->icr != UNDEF_REG)) {
    prv_clear(usart, ICR_ERRORS);
  }

  // The receive FIFO may hold several bytes
  while ((prv_getreg(usart, usart->regs->isr) & USART_ISR_RXNE) != 0U) {
    if (!pbl_uart_receive(&usart->uart, (uint8_t)prv_getreg(usart, usart->regs->rdr))) {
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
  .rx_suspend = prv_rx_suspend,
  .rx_resume = prv_rx_resume,
};

#include PBL_DT_INSTANCES(st_stm32_uart)
#include PBL_DT_INSTANCES(st_stm32f7_uart)
#include PBL_DT_INSTANCES(st_stm32h7_uart)
#include PBL_DT_INSTANCES(st_stm32l4_lpuart)
