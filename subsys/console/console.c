/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/board.h>
#include <pbl/console/console.h>
#include <pbl/drivers/uart.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/print.h>
#include <pbl/kernel/sched.h>

#include <console/console_private.h>

#ifdef CONFIG_SHELL
#include <pbl/shell/backend.h>
#include <pbl/shell/shell.h>

extern const struct pbl_shell shell_uart;

/* Whether the text written last, which is not of the shell, did not end its line */
static bool s_text_mid_line;
#endif

static PBL_MUTEX_DEFINE(s_tx_lock);
static char s_last_char = '\n';

static bool prv_can_lock(void) {
  return !(pbl_irq_is_locked() || pbl_in_isr() || !pbl_kernel_is_running() ||
           pbl_sched_is_locked());
}

void pbl_console_lock(void) {
  if (prv_can_lock()) {
    pbl_mutex_lock(&s_tx_lock, PBL_FOREVER);
  }
}

void pbl_console_unlock(void) {
  if (prv_can_lock()) {
    pbl_mutex_unlock(&s_tx_lock);
  }
}

void pbl_console_putchar(char c) {
  pbl_uart_poll_out(CONSOLE_UART, c);
}

void pbl_console_flush(void) {
  pbl_uart_flush(CONSOLE_UART);
}

void pbl_console_write_raw(const char *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    pbl_console_putchar(data[i]);
  }
  pbl_console_flush();
  if (len > 0) {
    s_last_char = data[len - 1];
  }
}

void pbl_console_write(const char *data, size_t len) {
  pbl_console_lock();
  pbl_console_write_raw(data, len);
  pbl_console_unlock();
}

void pbl_console__write_text(const char *data, size_t len) {
  size_t start = 0;

  if (len == 0) {
    return;
  }

  pbl_console_lock();
#ifdef CONFIG_SHELL
  /* A line of text takes the place of the prompt, which comes back after it */
  if (!s_text_mid_line && pbl_shell_at_prompt(&shell_uart)) {
    pbl_console_write_raw("\r\033[K", 4);
  }
#endif
  for (size_t i = 0; i < len; i++) {
    if (data[i] == '\n') {
      pbl_console_write_raw(&data[start], i - start);
      pbl_console_write_raw("\r\n", 2);
      start = i + 1;
    }
  }
  pbl_console_write_raw(&data[start], len - start);
#ifdef CONFIG_SHELL
  s_text_mid_line = data[len - 1] != '\n';
  if (!s_text_mid_line && pbl_shell_at_prompt(&shell_uart)) {
    pbl_shell_redraw(&shell_uart);
  }
#endif
  pbl_console_unlock();
}

void pbl_console_early_init(void) {
  const struct pbl_uart_config cfg = {.baudrate = CONFIG_CONSOLE_BAUDRATE};

  (void)pbl_uart_early_init(CONSOLE_UART, &cfg);
  pbl_print_set_output(pbl_console__write_text);
}

void pbl_console_log_begin(void) {
  pbl_console_lock();
#ifdef CONFIG_SHELL
  if (pbl_shell_at_prompt(&shell_uart)) {
    pbl_console_write_raw("\r\033[K", 4);
    return;
  }
#endif
  if (s_last_char != '\n') {
    pbl_console_write_raw("\r\n", 2);
  }
}

void pbl_console_log_end(void) {
#ifdef CONFIG_SHELL
  if (pbl_shell_at_prompt(&shell_uart)) {
    pbl_shell_redraw(&shell_uart);
  }
#endif
  pbl_console_unlock();
}

#ifdef CONFIG_SHELL
static void prv_shell_write(const struct pbl_shell *sh, const char *data, size_t len) {
  pbl_console_write(data, len);
}

static void prv_shell_lock(const struct pbl_shell *sh) {
  pbl_console_lock();
}

static void prv_shell_unlock(const struct pbl_shell *sh) {
  pbl_console_unlock();
}

static const struct pbl_shell_backend_api s_shell_api = {
  .write = prv_shell_write,
  .lock = prv_shell_lock,
  .unlock = prv_shell_unlock,
};

PBL_SHELL_DEFINE(shell_uart, "pebble> ", &s_shell_api, nullptr);

#endif

#ifdef CONFIG_CONSOLE_INPUT
static void prv_text_input(char c) {
#ifdef CONFIG_SHELL
  pbl_shell_input_from_isr(&shell_uart, c);
#endif
}

static void prv_rx(const struct pbl_uart *uart, uint8_t c, void *arg) {
  pbl_console__frame_input_from_isr((char)c, prv_text_input);
}

void pbl_console_enable_prompt(void) {
  (void)pbl_uart_rx_enable(CONSOLE_UART, prv_rx, nullptr);
#ifdef CONFIG_SHELL
  pbl_shell_start(&shell_uart);
#endif
}

void pbl_console_set_rx_enabled(bool enabled) {
  pbl_irq_lock();
  if (enabled) {
    (void)pbl_uart_rx_enable(CONSOLE_UART, prv_rx, nullptr);
  } else {
    (void)pbl_uart_rx_disable(CONSOLE_UART);
  }
  pbl_irq_unlock();
}
#endif
