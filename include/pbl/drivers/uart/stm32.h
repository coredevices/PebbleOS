/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_uart_stm32 STM32
 * @ingroup drivers_uart
 * @brief @ref drivers_uart driver for the STM32F4 and STM32H7 USART and UART.
 *
 * The FIFOs are on. Bytes are sent from the transmit buffer by the transmit FIFO
 * threshold interrupt, which refills the FIFO each time it is half empty. The STM32F4 ports, with
 * an older register layout and no FIFOs, send from the empty data register interrupt and are
 * defined with PBL_UART_STM32F4_DEFINE(), or, with a transmit DMA channel, from DMA transfers of
 * the buffered bytes. Received bytes come from
 * the receive interrupt or, with a receive DMA channel, from a cyclic transfer into a receive
 * buffer, drained when the line goes idle and at each half of the buffer. The baud rate comes from
 * the kernel clock of the port. An instance connects its interrupt itself, with priority @c
 * CONFIG_UART_STM32_IRQ_PRIO:
 *
 * @code{.c}
 * static const struct pbl_dma_chan s_usart1_rx_dma =
 *     PBL_DMA_CHAN(&s_dmamux1, 41, 41, DMA_SCR_TRBUFF);
 *
 * PBL_UART_STM32_DEFINE(s_usart1, "usart1", 0x40011000, PBL_SOC_IRQN_USART1,
 *                       PBL_CLK(STM32H7_RCC, STM32H7_CLK_USART1_CK), 115200,
 *                       &s_usart1_default, &s_usart1_rx_dma);
 * @endcode
 * @{
 */

/** @brief Size of the receive buffer of a port with a receive DMA channel, in bytes. */
#define PBL_UART_STM32_RX_BUF_SIZE 256U

/** @cond INTERNAL_HIDDEN */
struct pbl_uart_stm32_regs;

extern const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_f4;
extern const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_f7;
extern const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_lpuart;
extern const struct pbl_uart_stm32_regs pbl_uart_stm32_regs_h7;

struct pbl_uart_stm32_state {
  bool tx_pending;
  size_t tx_dma_len;
  uint32_t rx_pos;
};
/** @endcond */

/** @brief STM32 serial port. */
struct pbl_uart_stm32 {
  /** Serial port. */
  struct pbl_uart uart;
  /** Driver runtime state. */
  struct pbl_uart_stm32_state *state;
  /** Registers. */
  uintptr_t base;
  /** Register layout. */
  const struct pbl_uart_stm32_regs *regs;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Kernel clock. */
  struct pbl_clk clk;
  /** Pins, with a sleep state that deasserts RTS for a port its peer wakes. */
  struct pbl_pinctrl pinctrl;
  /** Interrupt of the CTS pin, which the peer of a suspended port wakes it with, or NULL. */
  const struct pbl_irq_spec *wake;
  /** Receive DMA channel, or NULL. */
  const struct pbl_dma_chan *rx_dma;
  /** Receive buffer of @ref PBL_UART_STM32_RX_BUF_SIZE bytes, with a receive DMA channel. */
  uint8_t *rx_buf;
  /** Transmit DMA channel, or NULL. */
  const struct pbl_dma_chan *tx_dma;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_uart_ops pbl_uart_stm32_ops;

#define PBL_UART_STM32_FIRST_(_first, ...)           _first
#define PBL_UART_STM32_SECOND_(_first, _second, ...) _second

// The kernel clock comes last, as a brace initializer has commas
#define PBL_UART_STM32_DEFINE_(sym, _regs, _name, _base, _irq, _baudrate, _pinctrl, _idle, _wake,  \
                               _rx_dma, _rx_buf, _tx_dma, ...)                                     \
  PBL_UART_STATE_DEFINE(sym);                                                                      \
  static struct pbl_uart_stm32_state sym##_stm32_state;                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_uart_stm32, struct pbl_uart, uart) = {                       \
    .uart = PBL_UART_INIT(sym, _name, nullptr, &pbl_uart_stm32_ops, _baudrate),                    \
    .state = &sym##_stm32_state,                                                                   \
    .base = (_base),                                                                               \
    .regs = (_regs),                                                                               \
    .irq = (_irq),                                                                                 \
    .clk = __VA_ARGS__,                                                                            \
    .pinctrl =                                                                                     \
        {                                                                                          \
          .states = {[PBL_PINCTRL_STATE_DEFAULT] = (_pinctrl), [PBL_PINCTRL_STATE_IDLE] = (_idle)} \
        },                                                                                         \
    .wake = (_wake),                                                                               \
    .rx_dma = (_rx_dma),                                                                           \
    .rx_buf = (_rx_buf),                                                                           \
    .tx_dma = (_tx_dma),                                                                           \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_UART_STM32_IRQ_PRIO, pbl_uart_stm32_irq_handler, &sym##_inst, 0)
/** @endcond */

/**
 * @brief Define a serial port on an STM32 USART or UART.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state.
 * @param ... Receive DMA channel, if any, which also gives the port its receive buffer.
 */
#define PBL_UART_STM32_DEFINE(sym, _name, _base, _irq, _clk, _baudrate, _pinctrl, ...)            \
  __VA_OPT__(                                                                                     \
      static uint8_t sym##_rx_buf[PBL_UART_STM32_RX_BUF_SIZE] PBL_ALIGNED(PBL_DCACHE_LINE_SIZE);) \
  PBL_UART_STM32_DEFINE_(sym, &pbl_uart_stm32_regs_h7, _name, _base, _irq, _baudrate, _pinctrl,   \
                         nullptr, nullptr,                                                        \
                         PBL_UART_STM32_FIRST_(__VA_ARGS__ __VA_OPT__(, ) nullptr),               \
                         PBL_UART_STM32_FIRST_(__VA_OPT__(sym##_rx_buf, ) nullptr), nullptr, _clk)

/**
 * @brief Define a serial port on a USART or UART without FIFOs, as those of the STM32L4.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state.
 */
#define PBL_UART_STM32F7_DEFINE(sym, _name, _base, _irq, _clk, _baudrate, _pinctrl)             \
  PBL_UART_STM32_DEFINE_(sym, &pbl_uart_stm32_regs_f7, _name, _base, _irq, _baudrate, _pinctrl, \
                         nullptr, nullptr, nullptr, nullptr, nullptr, _clk)

/**
 * @brief Define a serial port on an STM32 LPUART.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state.
 */
#define PBL_UART_STM32_LPUART_DEFINE(sym, _name, _base, _irq, _clk, _baudrate, _pinctrl)  \
  PBL_UART_STM32_DEFINE_(sym, &pbl_uart_stm32_regs_lpuart, _name, _base, _irq, _baudrate, \
                         _pinctrl, nullptr, nullptr, nullptr, nullptr, nullptr, _clk)

/**
 * @brief Define an STM32F4 port.
 *
 * @param sym Symbol of the port.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt line.
 * @param _clk Kernel clock, from PBL_CLK().
 * @param _baudrate Initial baud rate, in bits per second.
 * @param _pinctrl Default pin control state.
 * @param _idle Idle pin control state, which deasserts RTS while reception is suspended, or NULL.
 * @param _wake Interrupt of the CTS pin, which the peer of a suspended port wakes it with, from
 * PBL_IRQ_SPEC(), or PBL_IRQ_SPEC_NONE.
 * @param ... Receive DMA channel, if any, which also gives the port its receive buffer, then
 * transmit DMA channel, if any. Without them the port receives and sends through its interrupt.
 */
#define PBL_UART_STM32F4_DEFINE(sym, _name, _base, _irq, _clk, _baudrate, _pinctrl, _idle, _wake, \
                                ...)                                                              \
  __VA_OPT__(                                                                                     \
      static uint8_t sym##_rx_buf[PBL_UART_STM32_RX_BUF_SIZE] PBL_ALIGNED(PBL_DCACHE_LINE_SIZE);) \
  static const struct pbl_irq_spec sym##_wake_irq = _wake;                                        \
  PBL_UART_STM32_DEFINE_(                                                                         \
      sym, &pbl_uart_stm32_regs_f4, _name, _base, _irq, _baudrate, _pinctrl, _idle,               \
      &sym##_wake_irq, PBL_UART_STM32_FIRST_(__VA_ARGS__ __VA_OPT__(, ) nullptr),                 \
      PBL_UART_STM32_FIRST_(__VA_OPT__(sym##_rx_buf, ) nullptr),                                  \
      PBL_UART_STM32_SECOND_(__VA_ARGS__ __VA_OPT__(, ) nullptr, nullptr), _clk)

/**
 * @brief USART interrupt handler, connected by the port definition.
 *
 * @param uart Port.
 */
void pbl_uart_stm32_irq_handler(const struct pbl_uart_stm32 *uart);

/** @} */
