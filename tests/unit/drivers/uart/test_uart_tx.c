/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/uart/driver.h>

#include <pbl_test.h>

#define MAX_SEMS 4

// Fakes
///////////////////////////////////////////////////////////

static struct {
  const struct pbl_sem *sem;
  uint32_t count;
  uint32_t limit;
} s_sems[MAX_SEMS];

static bool s_in_isr;
static bool s_started;
static int s_stops;
// Bytes the port took, and how: 'p' polled, 'i' from the interrupt
static char s_line[64];
static char s_how[64];
static size_t s_line_len;
// Bytes the interrupt sends whenever a writer waits
static size_t s_irq_per_wait;
static int s_irq_locks;
// Whether a thread holds the port's turn to write, and the waits made without it
static bool s_turn;
static int s_waits_out_of_turn;
// Driver flushes, and those made with interrupts locked
static int s_flushes;
static int s_flushes_locked;

static void prv_irq(size_t max);

static uint32_t *prv_count(struct pbl_sem *s) {
  for (int i = 0; i < MAX_SEMS; i++) {
    if (s_sems[i].sem == s) {
      return &s_sems[i].count;
    }
  }
  for (int i = 0; i < MAX_SEMS; i++) {
    if (s_sems[i].sem == nullptr) {
      s_sems[i].sem = s;
      s_sems[i].count = s->initial;
      s_sems[i].limit = s->limit;
      return &s_sems[i].count;
    }
  }
  pbl_test_fail("too many semaphores");
  return nullptr;
}

void pbl_sem_init(struct pbl_sem *s, uint32_t initial, uint32_t limit) {
  s->initial = initial;
  s->limit = limit;
  for (int i = 0; i < MAX_SEMS; i++) {
    if (s_sems[i].sem == s) {
      s_sems[i].sem = nullptr;
    }
  }
  (void)prv_count(s);
}

void pbl_sem_give(struct pbl_sem *s) {
  uint32_t *count = prv_count(s);

  if (*count < s->limit) {
    (*count)++;
  }
}

// While a writer waits, the port's interrupt runs
int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  uint32_t *count = prv_count(s);

  if (!s_turn) {
    s_waits_out_of_turn++;
  }
  if (*count == 0U && s_irq_per_wait > 0U) {
    prv_irq(s_irq_per_wait);
  }
  if (*count == 0U) {
    return -EAGAIN;
  }
  (*count)--;

  return 0;
}

bool pbl_in_isr(void) {
  return s_in_isr;
}

bool pbl_irq_is_locked(void) {
  return false;
}

bool pbl_sched_is_locked(void) {
  return false;
}

bool pbl_kernel_is_running(void) {
  return true;
}

void pbl_irq_lock(void) {
  s_irq_locks++;
}

void pbl_irq_unlock(void) {
  s_irq_locks--;
}

int pbl_mutex_lock_lr(struct pbl_mutex *m, pbl_timeout_t timeout, uintptr_t lr) {
  pbl_test_assert(!s_turn);
  s_turn = true;

  return 0;
}

void pbl_mutex_unlock(struct pbl_mutex *m) {
  pbl_test_assert(s_turn);
  s_turn = false;
}

static void prv_take(const struct pbl_uart *uart, uint8_t c, char how) {
  pbl_test_assert(s_line_len < sizeof(s_line));
  s_line[s_line_len] = (char)c;
  s_how[s_line_len] = how;
  s_line_len++;
}

static int prv_init(const struct pbl_uart *uart) {
  return 0;
}

static int prv_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  return 0;
}

static void prv_poll_out(const struct pbl_uart *uart, uint8_t c) {
  pbl_test_assert(!s_started);
  prv_take(uart, c, 'p');
}

static void prv_tx_start(const struct pbl_uart *uart) {
  s_started = true;
}

static void prv_tx_stop(const struct pbl_uart *uart) {
  s_started = false;
  s_stops++;
}

static void prv_flush(const struct pbl_uart *uart) {
  s_flushes++;
  if (s_irq_locks > 0) {
    s_flushes_locked++;
  }
}

static int prv_rx_enable(const struct pbl_uart *uart) {
  return 0;
}

static void prv_rx_disable(const struct pbl_uart *uart) {
}

static const struct pbl_uart_ops s_ops = {
  .init = prv_init,
  .early_init = prv_init,
  .configure = prv_configure,
  .poll_out = prv_poll_out,
  .tx_start = prv_tx_start,
  .tx_stop = prv_tx_stop,
  .flush = prv_flush,
  .rx_enable = prv_rx_enable,
  .rx_disable = prv_rx_disable,
};

PBL_UART_STATE_DEFINE(s_port);
static const struct pbl_uart s_port = PBL_UART_INIT(s_port, "port", nullptr, &s_ops, 115200U);

PBL_UART_STATE_DEFINE(s_early);
static const struct pbl_uart s_early = PBL_UART_INIT(s_early, "early", nullptr, &s_ops, 115200U);

static const struct pbl_uart_ops s_polled_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .poll_out = prv_poll_out,
  .tx_start = pbl_uart_tx_start_polled,
  .rx_enable = prv_rx_enable,
  .rx_disable = prv_rx_disable,
};

PBL_UART_STATE_DEFINE(s_polled);
static const struct pbl_uart s_polled =
    PBL_UART_INIT(s_polled, "polled", nullptr, &s_polled_ops, 115200U);

// What the port's interrupt does: up to max bytes, then the line goes idle once empty
static void prv_irq(size_t max) {
  const uint8_t *data;
  size_t n;

  if (!s_started) {
    return;
  }

  while (max > 0U && (n = pbl_uart_tx_claim(&s_port, &data)) > 0U) {
    n = n < max ? n : max;
    for (size_t i = 0U; i < n; i++) {
      prv_take(&s_port, data[i], 'i');
    }
    pbl_uart_tx_done(&s_port, n);
    max -= n;
  }

  if (pbl_uart_tx_claim(&s_port, &data) == 0U) {
    s_started = false;
    pbl_uart_tx_idle(&s_port);
  }
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(uart_tx) {
  memset(s_sems, 0, sizeof(s_sems));
  s_in_isr = false;
  s_started = false;
  s_stops = 0;
  s_flushes = 0;
  s_flushes_locked = 0;
  s_line_len = 0U;
  s_irq_per_wait = 0U;
  s_irq_locks = 0;
  s_turn = false;
  s_waits_out_of_turn = 0;
  pbl_test_assert_eq(pbl_device_init(&s_port.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_polled.dev), 0);
}

PBL_TEST_TEARDOWN(uart_tx) {
  s_in_isr = true;
  pbl_uart_flush(&s_port);
  s_in_isr = false;
  // Threads wait in turns, and nothing is left locked
  pbl_test_assert(!s_turn);
  pbl_test_assert_eq(s_irq_locks, 0);
  pbl_test_assert_eq(s_waits_out_of_turn, 0);
}

PBL_TEST(uart_tx, a_port_that_never_waits_sends_at_once) {
  pbl_test_assert_eq(pbl_uart_write(&s_polled, "abc", 3U, PBL_FOREVER), 3);
  pbl_test_assert_eq(s_line_len, 3);
  pbl_test_assert(memcmp(s_line, "abc", 3) == 0);

  s_in_isr = true;
  pbl_test_assert_eq(pbl_uart_write(&s_polled, "0123456789", 10U, PBL_FOREVER), 10);
  pbl_test_assert_eq(s_line_len, 13);
  pbl_test_assert(memcmp(s_line, "abc0123456789", 13) == 0);
}

PBL_TEST(uart_tx, an_early_console_sends_polled) {
  const struct pbl_uart_config cfg = {.baudrate = 115200U};

  pbl_test_assert_eq(pbl_uart_early_init(&s_early, &cfg), 0);
  pbl_test_assert_eq(pbl_uart_write(&s_early, "abc", 3U, PBL_FOREVER), 3);

  pbl_test_assert(!s_started);
  pbl_test_assert_eq(s_line_len, 3);
  pbl_test_assert(memcmp(s_how, "ppp", 3) == 0);
}

PBL_TEST(uart_tx, queues_and_the_interrupt_sends) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abc", 3U, PBL_FOREVER), 3);
  pbl_test_assert(s_started);
  pbl_test_assert_eq(s_line_len, 0);

  prv_irq(SIZE_MAX);
  pbl_test_assert_eq(s_line_len, 3);
  pbl_test_assert(memcmp(s_line, "abc", 3) == 0);
  pbl_test_assert(memcmp(s_how, "iii", 3) == 0);
}

PBL_TEST(uart_tx, wraps_and_waits_for_room) {
  static const char text[] = "the quick brown fox";

  s_irq_per_wait = 5U;

  pbl_test_assert_eq(pbl_uart_write(&s_port, text, sizeof(text) - 1U, PBL_FOREVER),
                     sizeof(text) - 1U);
  prv_irq(SIZE_MAX);

  pbl_test_assert_eq(s_line_len, sizeof(text) - 1U);
  pbl_test_assert(memcmp(s_line, text, sizeof(text) - 1U) == 0);
}

PBL_TEST(uart_tx, times_out_without_room) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "0123456789", 10U, PBL_MSEC(10)), 8);
  pbl_test_assert_eq(pbl_uart_write(&s_port, "x", 1U, PBL_MSEC(10)), -ETIMEDOUT);
}

PBL_TEST(uart_tx, short_writes_are_queued_whole) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abcdef", 6U, PBL_FOREVER), 6);

  // Two bytes of room: none of it goes in
  pbl_test_assert_eq(pbl_uart_write(&s_port, "XYZ", 3U, PBL_MSEC(10)), -ETIMEDOUT);

  s_irq_per_wait = 4U;
  pbl_test_assert_eq(pbl_uart_write(&s_port, "XYZ", 3U, PBL_FOREVER), 3);
  prv_irq(SIZE_MAX);
  pbl_test_assert_eq(s_line_len, 9);
  pbl_test_assert(memcmp(s_line, "abcdefXYZ", 9) == 0);
}

PBL_TEST(uart_tx, interrupt_writes_that_fit_are_queued) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abcd", 4U, PBL_FOREVER), 4);
  prv_irq(1U);

  s_in_isr = true;
  pbl_test_assert_eq(pbl_uart_write(&s_port, "XY", 2U, PBL_FOREVER), 2);
  pbl_test_assert_eq(s_stops, 0);
  pbl_test_assert_eq(s_line_len, 1);

  prv_irq(SIZE_MAX);
  pbl_test_assert_eq(s_line_len, 6);
  pbl_test_assert(memcmp(s_line, "abcdXY", 6) == 0);
  pbl_test_assert(memcmp(s_how, "iiiiii", 6) == 0);
}

PBL_TEST(uart_tx, interrupt_writes_make_just_enough_room) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abcdefg", 7U, PBL_FOREVER), 7);
  prv_irq(1U);

  s_in_isr = true;
  pbl_test_assert_eq(pbl_uart_write(&s_port, "XYZ", 3U, PBL_FOREVER), 3);
  pbl_test_assert_eq(s_stops, 1);
  pbl_test_assert(s_started);
  pbl_test_assert_eq(s_line_len, 2);

  prv_irq(SIZE_MAX);
  pbl_test_assert_eq(s_line_len, 10);
  pbl_test_assert(memcmp(s_line, "abcdefgXYZ", 10) == 0);
  pbl_test_assert(memcmp(s_how, "ipiiiiiiii", 10) == 0);
}

PBL_TEST(uart_tx, interrupt_writes_longer_than_the_buffer_go_out_after_the_queue) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abc", 3U, PBL_FOREVER), 3);
  prv_irq(1U);

  s_in_isr = true;
  pbl_test_assert_eq(pbl_uart_write(&s_port, "123456789", 9U, PBL_FOREVER), 9);
  pbl_test_assert_eq(s_stops, 1);
  pbl_test_assert(!s_started);

  pbl_test_assert_eq(s_line_len, 12);
  pbl_test_assert(memcmp(s_line, "abc123456789", 12) == 0);
  pbl_test_assert(memcmp(s_how, "ippppppppppp", 12) == 0);

  // Back to queueing from a thread
  s_in_isr = false;
  pbl_test_assert_eq(pbl_uart_write(&s_port, "z", 1U, PBL_FOREVER), 1);
  pbl_test_assert(s_started);
}

PBL_TEST(uart_tx, poll_out_sends_what_is_queued_first) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "ab", 2U, PBL_FOREVER), 2);

  pbl_uart_poll_out(&s_port, 'c');

  pbl_test_assert_eq(s_line_len, 3);
  pbl_test_assert(memcmp(s_line, "abc", 3) == 0);
}

PBL_TEST(uart_tx, flush_waits_for_the_line) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abc", 3U, PBL_FOREVER), 3);
  s_irq_per_wait = SIZE_MAX;

  pbl_uart_flush(&s_port);

  pbl_test_assert_eq(s_line_len, 3);
  pbl_test_assert(memcmp(s_how, "iii", 3) == 0);
  pbl_test_assert_eq(s_stops, 0);
  // The port sends what it still holds with interrupts enabled
  pbl_test_assert_eq(s_flushes, 1);
  pbl_test_assert_eq(s_flushes_locked, 0);
}

PBL_TEST(uart_tx, flush_in_an_interrupt_sends_polled) {
  pbl_test_assert_eq(pbl_uart_write(&s_port, "abc", 3U, PBL_FOREVER), 3);

  s_in_isr = true;
  pbl_uart_flush(&s_port);

  pbl_test_assert_eq(s_line_len, 3);
  pbl_test_assert(memcmp(s_how, "ppp", 3) == 0);
  pbl_test_assert_eq(s_flushes_locked, 1);
}
