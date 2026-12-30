/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bottom.h"

#include <errno.h>
#include <stdatomic.h>
#include <stddef.h>

#include <pbl/drivers/uart/posix.h>
#include <pbl/util/misc.h>

#include <pbl_arch_posix.h>

static_assert(PBL_UART_POSIX_CONSOLE == PBL_UART_POSIX__CONSOLE);
static_assert(PBL_UART_POSIX_QEMU == PBL_UART_POSIX__QEMU);
static_assert(PBL_UART_POSIX_BT_HCI == PBL_UART_POSIX__BT_HCI);
static_assert(PBL_UART_POSIX_SERIAL == PBL_UART_POSIX__SERIAL);

static const struct pbl_uart *s_devices[PBL_UART_POSIX__NUM_CHANNELS];

struct rx {
  const struct pbl_uart *uart;
  uint8_t c;
};

static const struct pbl_uart_posix *prv_posix(const struct pbl_uart *uart) {
  return PBL_CONTAINER_OF(uart, const struct pbl_uart_posix, uart);
}

static void prv_rx_isr(void *arg) {
  const struct rx *rx = arg;

  (void)pbl_uart_receive(rx->uart, rx->c);
}

bool pbl_uart_posix__rx_enabled(enum pbl_uart_posix__channel channel) {
  const struct pbl_uart *uart = s_devices[channel];

  return uart != nullptr && atomic_load_explicit(&uart->state->rx_enabled, memory_order_relaxed);
}

void pbl_uart_posix__rx(enum pbl_uart_posix__channel channel, uint8_t c) {
  struct rx rx = {.uart = s_devices[channel], .c = c};

  if (rx.uart != nullptr) {
    pbl_posix_irq_run(prv_rx_isr, &rx);
  }
}

static int prv_init(const struct pbl_uart *uart) {
  uint8_t channel = prv_posix(uart)->channel;

  if (channel >= PBL_UART_POSIX__NUM_CHANNELS || s_devices[channel] != nullptr) {
    return -EINVAL;
  }

  s_devices[channel] = uart;
  pbl_uart_posix__bottom_start((enum pbl_uart_posix__channel)channel);

  return 0;
}

// The console reaches stdout before its channel starts, the other channels drop bytes
static int prv_early_init(const struct pbl_uart *uart) {
  return 0;
}

static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  if (cfg->parity != PBL_UART_PARITY_NONE || cfg->flow_ctrl != PBL_UART_FLOW_CTRL_NONE) {
    return -ENOTSUP;
  }

  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  pbl_uart_posix__bottom_write((enum pbl_uart_posix__channel)prv_posix(uart)->channel, c);
}

// The bottom half polls the class state to hold bytes back
static int prv_rx_enable(const struct pbl_uart *uart) {
  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
}

const struct pbl_uart_ops pbl_uart_posix_ops = {
  .init = prv_init,
  .early_init = prv_early_init,
  .configure = prv_configure,
  .poll_out = prv_poll_out,
  .tx_start = pbl_uart_tx_start_polled,
  .rx_enable = prv_rx_enable,
  .rx_disable = prv_rx_disable,
};

PBL_UART_POSIX_DEFINE(pbl_uart_posix_console, "console", PBL_UART_POSIX_CONSOLE, 115200);
PBL_UART_POSIX_DEFINE(pbl_uart_posix_qemu, "qemu", PBL_UART_POSIX_QEMU, 115200);
#ifdef CONFIG_UART_POSIX_BT_HCI
PBL_UART_POSIX_DEFINE(pbl_uart_posix_bt_hci, "bt_hci", PBL_UART_POSIX_BT_HCI, 115200);
#endif
#ifdef CONFIG_UART_POSIX_SERIAL
PBL_UART_POSIX_DEFINE(pbl_uart_posix_serial, "serial", PBL_UART_POSIX_SERIAL, 115200);
#endif
