/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/console/console.h>
#include <pbl/kernel/debug.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/sched.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/backend.h>
#include <pbl/logging/logging.h>

#include <logging/logging_private.h>
#include <pbl_test.h>

static char s_out[2048];
static size_t s_out_len;
static unsigned int s_log_begin;
static unsigned int s_log_end;
static unsigned int s_console_panics;
static size_t s_stack_free;
static uint64_t s_now_ms;
static bool s_irq_locked;
static bool s_in_isr;
static bool s_sched_locked;
static struct pbl_thread s_thread;
static struct pbl_thread *s_current;
static struct pbl_work *s_submitted;
static unsigned int s_submits;

void pbl_console_write_raw(const char *data, size_t len) {
  pbl_test_assert(s_out_len + len < sizeof(s_out));
  memcpy(&s_out[s_out_len], data, len);
  s_out_len += len;
  s_out[s_out_len] = '\0';
}

void pbl_console_log_begin(void) {
  s_log_begin++;
}

void pbl_console_log_end(void) {
  s_log_end++;
}

void pbl_console_panic(void) {
  s_console_panics++;
}

size_t pbl_stack_free(void) {
  return s_stack_free;
}

uint64_t pbl_realtime_ms(void) {
  return s_now_ms;
}

bool pbl_irq_is_locked(void) {
  return s_irq_locked;
}

bool pbl_in_isr(void) {
  return s_in_isr;
}

bool pbl_sched_is_locked(void) {
  return s_sched_locked;
}

struct pbl_thread *pbl_thread_current(void) {
  return s_current;
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  pbl_test_assert(q == &pbl_sys_workq);
  s_submitted = work;
  s_submits++;
  return true;
}

char pbl_log_get_level_char(const uint8_t log_level) {
  return log_level == LOG_LEVEL_ERROR ? 'E' : 'D';
}

static const struct pbl_log_backend *prv_backend(void) {
  return PBL_LOG_BACKEND_GET(uart);
}

static void prv_process(uint8_t level, const char *file, uint16_t line, const char *text,
                        uint8_t flags) {
  const struct pbl_log_msg msg = {
    .file = file,
    .text = text,
    .line = line,
    .level = level,
    .flags = flags,
  };

  prv_backend()->api->process(prv_backend(), &msg);
}

static void prv_flush(void) {
  struct pbl_work *work = s_submitted;

  pbl_test_assert(work != nullptr);
  s_submitted = nullptr;
  work->fn(work);
}

PBL_TEST_SETUP(log_uart) {
  s_out_len = 0U;
  s_out[0] = '\0';
  s_log_begin = 0U;
  s_log_end = 0U;
  s_console_panics = 0U;
  s_stack_free = 4096U;
  // 13:04:05.678 on some day
  s_now_ms = 86400000ULL * 3U + ((13U * 60U + 4U) * 60U + 5U) * 1000U + 678U;
  s_irq_locked = false;
  s_in_isr = false;
  s_sched_locked = false;
  strcpy(s_thread.name, "main");
  s_current = &s_thread;
  s_submitted = nullptr;
  s_submits = 0U;
  prv_backend()->api->init(prv_backend());
}

PBL_TEST(log_uart, defined) {
  pbl_test_assert_str_eq(prv_backend()->name, "uart");
  pbl_test_assert(atomic_load(&prv_backend()->state->enabled));
}

PBL_TEST(log_uart, line) {
  prv_process(LOG_LEVEL_DEBUG, "subsys/foo/bar.c", 42U, "hello", 0U);
#ifdef CONFIG_LOG_TASK_PREFIX
  pbl_test_assert_str_eq(s_out, "D M 13:04:05.678 bar.c:42> hello\r\n");
#else
  pbl_test_assert_str_eq(s_out, "D - 13:04:05.678 bar.c:42> hello\r\n");
#endif
  pbl_test_assert_eq(s_log_begin, 1);
  pbl_test_assert_eq(s_log_end, 1);
}

#ifdef CONFIG_LOG_TASK_PREFIX
PBL_TEST(log_uart, unknown_thread) {
  s_current = nullptr;
  prv_process(LOG_LEVEL_ERROR, "a.c", 1U, "x", 0U);
  pbl_test_assert_str_eq(s_out, "E ? 13:04:05.678 a.c:1> x\r\n");

  // A thread without a name
  s_out_len = 0U;
  s_current = &s_thread;
  s_thread.name[0] = '\0';
  prv_process(LOG_LEVEL_ERROR, "a.c", 1U, "x", 0U);
  pbl_test_assert_str_eq(s_out, "E ? 13:04:05.678 a.c:1> x\r\n");
}
#endif

PBL_TEST(log_uart, stack_full) {
  // No room for formatting the time
  s_stack_free = LOGGING_MIN_STACK_FOR_SPRINTF - 1U;
  s_current = nullptr;
  prv_process(LOG_LEVEL_DEBUG, "a.c", 7U, "x", 0U);
  pbl_test_assert(strstr(s_out, " [STK FULL] a.c:7> x\r\n") != nullptr);
}

PBL_TEST(log_uart, fault) {
  prv_process(LOG_LEVEL_ERROR, "a.c", 1U, "crash", PBL_LOG_MSG_FAULT);
  pbl_test_assert_str_eq(s_out, "crash\r\n");
  pbl_test_assert_eq(s_log_begin, 0);
}

PBL_TEST(log_uart, sync_from_isr) {
  // Not deferred unless asynchronous
  s_in_isr = true;
  prv_process(LOG_LEVEL_DEBUG, "a.c", 1U, "now", 0U);
  pbl_test_assert(strstr(s_out, "now\r\n") != nullptr);
  pbl_test_assert_eq(s_submits, 0);
}

PBL_TEST(log_uart, deferred) {
  bool *const conds[] = {&s_irq_locked, &s_in_isr, &s_sched_locked};

  for (size_t i = 0U; i < 3U; i++) {
    *conds[i] = true;
    prv_process(LOG_LEVEL_DEBUG, "a.c", 1U, "later", PBL_LOG_MSG_ASYNC);
    *conds[i] = false;
    pbl_test_assert_eq(s_out_len, 0);
    pbl_test_assert_eq(s_submits, 1);
    prv_flush();
    pbl_test_assert(strstr(s_out, "> later\r\n") != nullptr);
    s_out_len = 0U;
    s_submits = 0U;
  }
}

PBL_TEST(log_uart, deferred_queue) {
  char long_text[200];
  char expected[2U + 128U + 3U];

  memset(long_text, 'a', sizeof(long_text) - 1U);
  long_text[sizeof(long_text) - 1U] = '\0';

  s_in_isr = true;
  prv_process(LOG_LEVEL_ERROR, "a.c", 1U, "one", PBL_LOG_MSG_ASYNC);
  prv_process(LOG_LEVEL_DEBUG, "a.c", 1U, "two", PBL_LOG_MSG_ASYNC);
  prv_process(LOG_LEVEL_DEBUG, "a.c", 1U, long_text, PBL_LOG_MSG_ASYNC);
  s_in_isr = false;
  // Submitted once, while the queue was empty
  pbl_test_assert_eq(s_submits, 1);

  prv_flush();
  pbl_test_assert(strncmp(s_out, "E ", 2U) == 0);
  pbl_test_assert(strstr(s_out, ":0> one\r\nD ") != nullptr);
  pbl_test_assert(strstr(s_out, ":0> two\r\nD ") != nullptr);
  // Cut to 128 characters
  snprintf(expected, sizeof(expected), "> %.128s\r\n", long_text);
  pbl_test_assert(strstr(s_out, expected) != nullptr);
}

PBL_TEST(log_uart, deferred_overflow) {
  char text[101];
  unsigned int lines = 0U;

  memset(text, 'b', sizeof(text) - 1U);
  text[sizeof(text) - 1U] = '\0';

  // 256 bytes hold two of these, then a mark for each of the others
  s_in_isr = true;
  for (unsigned int i = 0U; i < 4U; i++) {
    prv_process(LOG_LEVEL_DEBUG, "a.c", 1U, text, PBL_LOG_MSG_ASYNC);
  }
  s_in_isr = false;

  prv_flush();
  for (const char *p = s_out; (p = strstr(p, "\r\n")) != nullptr; p += 2) {
    lines++;
  }
  pbl_test_assert_eq(lines, 4);
  pbl_test_assert(strstr(strstr(s_out, "> ISR message dropped\r\n") + 1,
                         "> ISR message dropped\r\n") != nullptr);
}

PBL_TEST(log_uart, panic) {
  s_in_isr = true;
  prv_process(LOG_LEVEL_DEBUG, "a.c", 1U, "pending", PBL_LOG_MSG_ASYNC);
  pbl_test_assert_eq(s_out_len, 0);

  // Written out at once
  prv_backend()->api->panic(prv_backend());
  pbl_test_assert(strstr(s_out, "> pending\r\n") != nullptr);
  pbl_test_assert_eq(s_console_panics, 1U);
}
