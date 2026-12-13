/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sched.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/backend.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#include <logging/backends/flash.h>
#include <logging/logging_private.h>
#include <pbl_test.h>

#define HDR_LEN    sizeof(LogBinaryMessage)
#define MAX_STORED 64U

// What the storage took: messages of their own length, one after the other
static uint8_t s_storage[8192];
static uint32_t s_next_addr;
static uint32_t s_starts[MAX_STORED];
static uint8_t s_lens[MAX_STORED];
static unsigned int s_stored;
static unsigned int s_start_fails;
static bool s_storage_init;
static bool s_storage_disabled;

static const struct pbl_log_backend *s_started;

static bool s_defer;
static pbl_work_call_fn_t s_deferred_fn;
static void *s_deferred_data;
static unsigned int s_calls;

static bool s_irq_locked;
static bool s_in_isr;
static bool s_sched_locked;

static bool s_log_in_write;
static bool s_in_write;

static const struct pbl_mutex *s_held[8];
static unsigned int s_num_held;

static void prv_log(const char *text, uint16_t line, uint8_t flags, const uint8_t *app_uuid);

int pbl_mutex_lock_lr(struct pbl_mutex *m, pbl_timeout_t timeout, uintptr_t lr) {
  pbl_test_assert(s_num_held < PBL_ARRAY_SIZE(s_held));
  s_held[s_num_held++] = m;
  return 0;
}

void pbl_mutex_unlock(struct pbl_mutex *m) {
  for (unsigned int i = s_num_held; i > 0U; i--) {
    if (s_held[i - 1U] == m) {
      memmove(&s_held[i - 1U], &s_held[i], (s_num_held - i) * sizeof(s_held[0]));
      s_num_held--;
      return;
    }
  }
  pbl_test_assert(false);
}

bool pbl_mutex_is_owner(const struct pbl_mutex *m) {
  for (unsigned int i = 0U; i < s_num_held; i++) {
    if (s_held[i] == m) {
      return true;
    }
  }
  return false;
}

void pbl_log__flash_storage_init(void) {
  s_storage_init = true;
}

bool pbl_log__flash_storage_is_enabled(void) {
  return !s_storage_disabled;
}

uint32_t pbl_log__flash_storage_log_start(uint8_t msg_length) {
  uint32_t addr = s_next_addr;

  if (s_storage_disabled) {
    return PBL_LOG__FLASH_INVALID_ADDR;
  }
  if (s_start_fails != 0U) {
    s_start_fails--;
    return PBL_LOG__FLASH_INVALID_ADDR;
  }
  pbl_test_assert(s_stored < MAX_STORED);
  pbl_test_assert(addr + msg_length <= sizeof(s_storage));
  s_starts[s_stored] = addr;
  s_lens[s_stored] = msg_length;
  s_stored++;
  s_next_addr += msg_length;
  return addr;
}

bool pbl_log__flash_storage_write(const uint8_t *data, uint32_t addr, uint32_t len) {
  // As the flash class does when a write fails
  if (s_log_in_write && !s_in_write) {
    s_in_write = true;
    prv_log("logged by the write", 99U, 0U, nullptr);
    s_in_write = false;
  }
  pbl_test_assert(addr + len <= s_next_addr);
  memcpy(&s_storage[addr], data, len);
  return true;
}

void pbl_log_backend_start(const struct pbl_log_backend *backend) {
  s_started = backend;
}

bool pbl_sys_work_call(pbl_work_call_fn_t fn, void *data) {
  s_calls++;
  if (s_defer) {
    s_deferred_fn = fn;
    s_deferred_data = data;
  } else {
    fn(data);
  }
  return true;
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

static const struct pbl_log_backend *prv_backend(void) {
  return PBL_LOG_BACKEND_GET(flash);
}

static void prv_log(const char *text, uint16_t line, uint8_t flags, const uint8_t *app_uuid) {
  const struct pbl_log_msg msg = {
    .file = "subsys/a_rather_long_name.c",
    .text = text,
    .app_uuid = app_uuid,
    .timestamp = 0x01020304U,
    .line = line,
    .level = LOG_LEVEL_INFO,
    .text_len = (uint8_t)strlen(text),
    .flags = flags,
  };

  prv_backend()->api->process(prv_backend(), &msg);
}

static void prv_run_deferred(void) {
  pbl_work_call_fn_t fn = s_deferred_fn;

  pbl_test_assert(fn != nullptr);
  s_deferred_fn = nullptr;
  fn(s_deferred_data);
}

// Stored message i holds text, from line
static void prv_assert_stored(unsigned int i, const char *text, uint16_t line) {
  const LogBinaryMessage *m;
  size_t len = strlen(text);

  pbl_test_assert(i < s_stored);
  pbl_test_assert_eq(s_lens[i], HDR_LEN + len);
  m = (const LogBinaryMessage *)&s_storage[s_starts[i]];
  pbl_test_assert_eq(pbl_be32_to_cpu(m->timestamp), 0x01020304U);
  pbl_test_assert_eq(m->log_level, LOG_LEVEL_INFO);
  pbl_test_assert_eq(m->message_length, len);
  pbl_test_assert_eq(pbl_be16_to_cpu(m->line_number), line);
  // Cut to the field, without a terminator
  pbl_test_assert_mem_eq(m->filename, "subsys/a_rather_", 16U);
  pbl_test_assert_mem_eq(m->message, text, len);
}

PBL_TEST_SETUP(log_flash_backend) {
  s_next_addr = 0U;
  s_stored = 0U;
  s_start_fails = 0U;
  s_storage_init = false;
  s_storage_disabled = false;
  s_started = nullptr;
  s_defer = false;
  s_deferred_fn = nullptr;
  s_calls = 0U;
  s_irq_locked = false;
  s_in_isr = false;
  s_sched_locked = false;
  s_log_in_write = false;
  s_in_write = false;
  s_num_held = 0U;
  pbl_log_flash_init();
}

PBL_TEST(log_flash_backend, init) {
  pbl_test_assert(s_storage_init);
  pbl_test_assert_ptr_eq(s_started, prv_backend());
  pbl_test_assert_str_eq(prv_backend()->name, "flash");
  pbl_test_assert(prv_backend()->api->replay);
  // Started once the storage is up, not before
  pbl_test_assert(!atomic_load(&prv_backend()->state->enabled));
}

PBL_TEST(log_flash_backend, sync) {
  prv_log("hello", 12U, 0U, nullptr);
  pbl_test_assert_eq(s_stored, 1);
  prv_assert_stored(0U, "hello", 12U);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(log_flash_backend, async) {
  s_defer = true;
  prv_log("one", 1U, PBL_LOG_MSG_ASYNC, nullptr);
  prv_log("two", 2U, PBL_LOG_MSG_ASYNC, nullptr);
  // Scheduled once
  pbl_test_assert_eq(s_calls, 1);
  pbl_test_assert_eq(s_stored, 0);

  prv_run_deferred();
  pbl_test_assert_eq(s_stored, 2);
  prv_assert_stored(0U, "one", 1U);
  prv_assert_stored(1U, "two", 2U);

  // Scheduled again for the next one
  prv_log("three", 3U, PBL_LOG_MSG_ASYNC, nullptr);
  pbl_test_assert_eq(s_calls, 2);
  prv_run_deferred();
  prv_assert_stored(2U, "three", 3U);
}

PBL_TEST(log_flash_backend, sync_flushes_pending) {
  s_defer = true;
  prv_log("async", 1U, PBL_LOG_MSG_ASYNC, nullptr);
  prv_log("sync", 2U, 0U, nullptr);
  pbl_test_assert_eq(s_stored, 2);
  prv_assert_stored(0U, "async", 1U);
  prv_assert_stored(1U, "sync", 2U);

  // Nothing left for the work
  prv_run_deferred();
  pbl_test_assert_eq(s_stored, 2);
}

PBL_TEST(log_flash_backend, not_stored) {
  static const uint8_t uuid[16] = {1};

  prv_log("app", 1U, 0U, uuid);
  prv_log("fault", 1U, PBL_LOG_MSG_FAULT, nullptr);
  s_irq_locked = true;
  prv_log("irq", 1U, 0U, nullptr);
  s_irq_locked = false;
  s_in_isr = true;
  prv_log("isr", 1U, 0U, nullptr);
  s_in_isr = false;
  s_sched_locked = true;
  prv_log("sched", 1U, 0U, nullptr);
  s_sched_locked = false;

  pbl_test_assert_eq(s_stored, 0);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(log_flash_backend, storage_refuses) {
  // The message stays buffered for the next try
  s_start_fails = 1U;
  prv_log("first", 1U, 0U, nullptr);
  pbl_test_assert_eq(s_stored, 0);

  prv_log("second", 2U, 0U, nullptr);
  pbl_test_assert_eq(s_stored, 2);
  prv_assert_stored(0U, "first", 1U);
  prv_assert_stored(1U, "second", 2U);
}

PBL_TEST(log_flash_backend, buffer_full) {
  char text[64];

  // More than the buffer holds: it is flushed to make room, in order
  s_defer = true;
  for (unsigned int i = 0U; i < 40U; i++) {
    snprintf(text, sizeof(text), "message %02u, long enough to fill the buffer", i);
    prv_log(text, (uint16_t)i, PBL_LOG_MSG_ASYNC, nullptr);
  }
  pbl_test_assert(s_stored > 0U);
  pbl_test_assert(s_stored < 40U);

  prv_run_deferred();
  pbl_test_assert_eq(s_stored, 40);
  for (unsigned int i = 0U; i < 40U; i++) {
    snprintf(text, sizeof(text), "message %02u, long enough to fill the buffer", i);
    prv_assert_stored(i, text, (uint16_t)i);
  }
}

PBL_TEST(log_flash_backend, storage_disabled_drops) {
  char text[64];

  // More than the buffer holds, without ever blocking
  s_storage_disabled = true;
  for (unsigned int i = 0U; i < 40U; i++) {
    snprintf(text, sizeof(text), "message %02u, long enough to fill the buffer", i);
    prv_log(text, (uint16_t)i, 0U, nullptr);
  }
  pbl_test_assert_eq(s_stored, 0);

  s_storage_disabled = false;
  prv_log("after", 1U, 0U, nullptr);
  pbl_test_assert_eq(s_stored, 1);
  prv_assert_stored(0U, "after", 1U);
}

PBL_TEST(log_flash_backend, log_from_inside_the_write) {
  char text[64];

  // More than the buffer holds, each write logging in turn: those are dropped
  s_defer = true;
  s_log_in_write = true;
  for (unsigned int i = 0U; i < 40U; i++) {
    snprintf(text, sizeof(text), "message %02u, long enough to fill the buffer", i);
    prv_log(text, (uint16_t)i, PBL_LOG_MSG_ASYNC, nullptr);
  }

  prv_run_deferred();
  pbl_test_assert_eq(s_stored, 40);
  for (unsigned int i = 0U; i < 40U; i++) {
    snprintf(text, sizeof(text), "message %02u, long enough to fill the buffer", i);
    prv_assert_stored(i, text, (uint16_t)i);
  }
  pbl_test_assert_eq(s_num_held, 0);
}
