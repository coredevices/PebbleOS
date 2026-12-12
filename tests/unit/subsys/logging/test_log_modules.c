/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <pbl/kernel/compiler.h>

#include <pbl_test.h>

// Exercise the production module macros with this suite's explicit Kconfig symbols.
#undef UNITTEST
#include <pbl/logging/logging.h>
#define UNITTEST 1

#include <pbl/logging/backend.h>

#include <logging/logging_private.h>

PBL_LOG_MODULE_DEFINE(test_runtime, CONFIG_TEST_RUNTIME_LOG_LEVEL);

extern bool g_pbl_log_enabled;
void test_log_runtime_peer(void);
void test_log_static_peer(int *evaluations);

static LogState s_state;
static int s_serial_count;
static int s_flash_count;
static uint8_t s_serial_level;
static uint8_t s_flash_level;
static bool s_serial_async;
static bool s_flash_async;
static char s_message[LOG_BUFFER_LENGTH];
static char s_flash_message[LOG_BUFFER_LENGTH];

LogState *pbl_log__state_get(void) {
  return &s_state;
}

void pbl_log__state_release(LogState *state) {
}

uint32_t pbl_log__stack_free(void) {
  return 1024;
}

uint32_t pbl_log__time(void) {
  return 0;
}

// Only the default hooks use these.
bool pbl_kernel_is_running(void) {
  return false;
}

size_t pbl_stack_free(void) {
  return 1024;
}

static void prv_serial_process(const struct pbl_log_backend *backend,
                               const struct pbl_log_msg *msg) {
  s_serial_count++;
  s_serial_level = msg->level;
  s_serial_async = msg->flags & PBL_LOG_MSG_ASYNC;
  snprintf(s_message, sizeof(s_message), "%s", msg->text);
}

static const struct pbl_log_backend_api s_serial_api = {
  .process = prv_serial_process,
};

PBL_LOG_BACKEND_DEFINE(test_serial, s_serial_api, LOG_LEVEL_INFO, true);

static void prv_flash_process(const struct pbl_log_backend *backend,
                              const struct pbl_log_msg *msg) {
  pbl_test_assert_eq(msg->text_len, strlen(msg->text));
  s_flash_count++;
  s_flash_level = msg->level;
  s_flash_async = msg->flags & PBL_LOG_MSG_ASYNC;
  snprintf(s_flash_message, sizeof(s_flash_message), "%s", msg->text);
}

static const struct pbl_log_backend_api s_flash_api = {
  .process = prv_flash_process,
  .replay = true,
};

PBL_LOG_BACKEND_DEFINE(test_flash, s_flash_api, LOG_LEVEL_INFO, true);

PBL_TEST_SETUP(log_modules) {
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, CONFIG_TEST_RUNTIME_LOG_LEVEL);
  s_state = (LogState){};
  s_serial_count = s_flash_count = 0;
  s_serial_level = s_flash_level = 0;
  s_serial_async = s_flash_async = false;
  s_message[0] = '\0';
  s_flash_message[0] = '\0';
  g_pbl_log_enabled = true;
  pbl_log_backend_set_level(PBL_LOG_BACKEND_GET(test_serial), LOG_LEVEL_INFO);
  pbl_log_backend_set_level(PBL_LOG_BACKEND_GET(test_flash), LOG_LEVEL_INFO);
  pbl_log_backend_enable(PBL_LOG_BACKEND_GET(test_flash));
}

PBL_TEST(log_modules, default_filters_debug_without_evaluating_arguments) {
  int evaluations = 0;
  PBL_LOG_DBG("debug %d", ++evaluations);
  pbl_test_assert_eq(evaluations, 0);
  pbl_test_assert_eq(s_serial_count, 0);
  pbl_test_assert_eq(s_flash_count, 0);
  PBL_LOG_INFO("info");
  pbl_test_assert_eq(s_serial_count, 1);
  pbl_test_assert_eq(s_flash_count, 1);
  pbl_test_assert_str_eq(s_message, "test_runtime: info");
}

PBL_TEST(log_modules, debug_reaches_both_sinks_with_original_severity) {
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_DEBUG);
  PBL_LOG_DBG("debug");
  pbl_test_assert_eq(s_serial_count, 1);
  pbl_test_assert_eq(s_flash_count, 1);
  pbl_test_assert_eq(s_serial_level, LOG_LEVEL_DEBUG);
  pbl_test_assert_eq(s_flash_level, LOG_LEVEL_DEBUG);
  pbl_test_assert(s_serial_async && s_flash_async);
  PBL_LOG_SYNC_DBG("sync debug");
  pbl_test_assert_eq(s_serial_count, 2);
  pbl_test_assert_eq(s_flash_count, 2);
  pbl_test_assert(!s_serial_async && !s_flash_async);
}

PBL_TEST(log_modules, level_is_shared_across_files_and_resets) {
  test_log_runtime_peer();
  pbl_test_assert_eq(s_flash_count, 0);
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_DEBUG);
  test_log_runtime_peer();
  pbl_test_assert_eq(s_flash_count, 1);
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, CONFIG_TEST_RUNTIME_LOG_LEVEL);
  test_log_runtime_peer();
  pbl_test_assert_eq(s_flash_count, 1);
}

PBL_TEST(log_modules, other_modules_keep_their_filters) {
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_DEBUG);
  int evaluations = 0;
  test_log_static_peer(&evaluations);
  pbl_test_assert_eq(evaluations, 0);
  pbl_test_assert_eq(s_flash_count, 1);
  // A debug message from another compiled-in source still obeys the sink levels.
  pbl_log(LOG_LEVEL_DEBUG, __FILE__, __LINE__, "other debug");
  pbl_test_assert_eq(s_serial_count, 1);
  pbl_test_assert_eq(s_flash_count, 1);
}

PBL_TEST(log_modules, verbose_can_be_enabled_at_runtime) {
  int evaluations = 0;
  PBL_LOG_VERBOSE("verbose %d", ++evaluations);
  pbl_test_assert_eq(evaluations, 0);
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_DEBUG_VERBOSE);
  pbl_test_assert_eq(PBL_LOG_MODULE_LEVEL_GET(test_runtime), LOG_LEVEL_DEBUG_VERBOSE);
  PBL_LOG_VERBOSE("verbose %d", ++evaluations);
  pbl_test_assert_eq(evaluations, 1);
  pbl_test_assert_eq(s_serial_count, 1);
  pbl_test_assert_eq(s_flash_count, 1);
  pbl_test_assert_eq(s_serial_level, LOG_LEVEL_DEBUG_VERBOSE);
  pbl_test_assert_eq(s_flash_level, LOG_LEVEL_DEBUG_VERBOSE);
}

PBL_TEST(log_modules, off_and_warning_levels) {
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_WARNING);
  PBL_LOG_INFO("info");
  PBL_LOG_WRN("warning");
  pbl_test_assert_eq(s_flash_count, 1);
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_OFF);
  PBL_LOG_ERR("error");
  PBL_LOG_ALWAYS("always");
  pbl_test_assert_eq(s_flash_count, 1);
}

PBL_TEST(log_modules, global_disable_applies) {
  PBL_LOG_MODULE_LEVEL_SET(test_runtime, LOG_LEVEL_DEBUG);
  g_pbl_log_enabled = false;
  PBL_LOG_DBG("disabled");
  pbl_test_assert_eq(s_serial_count, 0);
  pbl_test_assert_eq(s_flash_count, 0);
  g_pbl_log_enabled = true;
  PBL_LOG_DBG("enabled");
  pbl_test_assert_eq(s_serial_count, 1);
  pbl_test_assert_eq(s_flash_count, 1);
}

PBL_TEST(log_modules, backend_levels_and_disable) {
  const struct pbl_log_backend *flash = PBL_LOG_BACKEND_GET(test_flash);
  pbl_log(LOG_LEVEL_DEBUG, __FILE__, __LINE__, "debug");
  pbl_test_assert_eq(s_serial_count, 0);
  pbl_test_assert_eq(s_flash_count, 0);
  pbl_log_backend_set_level(flash, LOG_LEVEL_DEBUG);
  pbl_log(LOG_LEVEL_DEBUG, __FILE__, __LINE__, "debug");
  pbl_test_assert_eq(s_serial_count, 0);
  pbl_test_assert_eq(s_flash_count, 1);
  pbl_log_backend_disable(flash);
  pbl_log(LOG_LEVEL_ERROR, __FILE__, __LINE__, "error");
  pbl_test_assert_eq(s_serial_count, 1);
  pbl_test_assert_eq(s_flash_count, 1);
  pbl_log_backend_enable(flash);
  pbl_log_backend_set_level(flash, LOG_LEVEL_INFO);
  pbl_test_assert(pbl_log_backend_get_by_name("test_flash") == flash);
  pbl_test_assert(pbl_log_backend_get_by_name("nope") == nullptr);
}

PBL_TEST(log_modules, start_replays_messages_logged_while_disabled) {
  const struct pbl_log_backend *flash = PBL_LOG_BACKEND_GET(test_flash);
  pbl_log_backend_disable(flash);
  pbl_log(LOG_LEVEL_ERROR, __FILE__, __LINE__, "early");
  pbl_log(LOG_LEVEL_DEBUG, __FILE__, __LINE__, "not wanted");
  pbl_test_assert_eq(s_flash_count, 0);

  pbl_log_backend_start(flash);
  pbl_test_assert(pbl_log_backend_is_enabled(flash));
  pbl_test_assert(s_flash_count >= 1);
  pbl_test_assert_str_eq(s_flash_message, "early");
  pbl_test_assert_eq(s_flash_level, LOG_LEVEL_ERROR);

  const int count = s_flash_count;
  pbl_log(LOG_LEVEL_ERROR, __FILE__, __LINE__, "live");
  pbl_test_assert_eq(s_flash_count, count + 1);
  pbl_test_assert_str_eq(s_flash_message, "live");
}

PBL_TEST(log_modules, long_message_length_matches_text) {
  char buffer[LOG_BUFFER_LENGTH];
  char text[300];
  memset(text, 'a', sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';

  int len = pbl_log_get_bin_format(buffer, sizeof(buffer), LOG_LEVEL_DEBUG, __FILE__, __LINE__,
                                   "%s", text);

  const LogBinaryMessage *msg = (const LogBinaryMessage *)buffer;
  const size_t max_message_length = sizeof(buffer) - sizeof(LogBinaryMessage);
  pbl_test_assert_eq(msg->message_length, max_message_length - 1);
  pbl_test_assert_eq(strlen(msg->message), msg->message_length);
  pbl_test_assert_eq(len, sizeof(LogBinaryMessage) + msg->message_length);
}

PBL_TEST(log_modules, start_does_not_replay_without_replay) {
  const struct pbl_log_backend *serial = PBL_LOG_BACKEND_GET(test_serial);
  pbl_log_backend_disable(serial);
  pbl_log(LOG_LEVEL_ERROR, __FILE__, __LINE__, "not kept");

  pbl_log_backend_start(serial);
  pbl_test_assert(pbl_log_backend_is_enabled(serial));
  pbl_test_assert_eq(s_serial_count, 0);

  const struct pbl_log_backend *flash = PBL_LOG_BACKEND_GET(test_flash);
  pbl_log_backend_disable(flash);
  s_flash_message[0] = '\0';
  pbl_log_backend_start(flash);
  pbl_test_assert(strcmp(s_flash_message, "not kept") != 0);
}
