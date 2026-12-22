/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/pp/session.h>
#include <pbl/settings/settings.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/app_session.h>

static const enum pbl_pp_capability s_live_capabilities = (PBL_PP_CAP_INFINITE_LOG_DUMPING);

// Fakes & Stubs
////////////////////////////////////////////////////////////////////////////////////////////////////

static PebbleProcessMd s_app_md;
bool process_manager_get_uuid(PebbleTask task, Uuid *uuid) {
  *uuid = s_app_md.uuid;
  return true;
}

uint64_t pbl_pp_session_get_capabilities(const struct pbl_pp_session *session) {
  if (!session) {
    return 0;
  }
  return s_live_capabilities;
}

FAKE_VALUE_FUNC(struct pbl_pp_session *, pbl_pp_session_get_system);
FAKE_VALUE_FUNC(struct pbl_pp_session *, app_session_get_current);
FAKE_VOID_FUNC(pbl_settings_read_key, struct pbl_settings_file *, void *, size_t);
FAKE_VOID_FUNC(pbl_settings_read_val, struct pbl_settings_file *, void *, size_t);
FAKE_VALUE_FUNC(int, pbl_settings_open, struct pbl_settings_file *, const char *, int);
FAKE_VOID_FUNC(pbl_settings_close, struct pbl_settings_file *);
FAKE_VALUE_FUNC(int, pbl_settings_get, struct pbl_settings_file *, const void *, size_t, void *,
                size_t);
FAKE_VALUE_FUNC(int, pbl_settings_set, struct pbl_settings_file *, const void *, size_t,
                const void *, size_t);
FAKE_VALUE_FUNC(int, pbl_settings_delete, struct pbl_settings_file *, const void *, size_t);
FAKE_VALUE_FUNC(int, pbl_settings_rewrite, struct pbl_settings_file *, pbl_settings_rewrite_cb_t,
                void *);

#define FAKES(FAKE)               \
  FAKE(pbl_settings_read_key)     \
  FAKE(pbl_settings_read_val)     \
  FAKE(pbl_pp_session_get_system) \
  FAKE(app_session_get_current)   \
  FAKE(pbl_settings_open)         \
  FAKE(pbl_settings_close)        \
  FAKE(pbl_settings_get)          \
  FAKE(pbl_settings_set)          \
  FAKE(pbl_settings_delete)       \
  FAKE(pbl_settings_rewrite)

static uint64_t s_get_value;
static int prv_settings_file_get(struct pbl_settings_file *file, const void *key, size_t key_len,
                                 void *val_out, size_t val_out_len) {
  *((uint64_t *)val_out) = s_get_value;
  return 0;
}

static uint64_t s_set_value;
static int prv_settings_file_set(struct pbl_settings_file *file, const void *key, size_t key_len,
                                 const void *val, size_t val_len) {
  pbl_test_assert_eq(val_len, sizeof(uint64_t));
  s_set_value = *(uint64_t *)val;
  return 0;
}

static void prv_set_cache(uint64_t value) {
  s_get_value = value;
  pbl_settings_get_fake.custom_fake = prv_settings_file_get;
}

// Helpers
////////////////////////////////////////////////////////////////////////////////////////////////////

// Tests
////////////////////////////////////////////////////////////////////////////////////////////////////

static struct pbl_pp_session *s_fake_app_session = (struct pbl_pp_session *)~0;

PBL_TEST_SETUP(app_session_capabilities) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  pbl_settings_get_fake.return_val = -ENOENT;
  pbl_settings_set_fake.custom_fake = prv_settings_file_set;
  s_app_md = (PebbleProcessMd){};
}

PBL_TEST_TEARDOWN(app_session_capabilities) {
}

PBL_TEST(app_session_capabilities, no_cache_file_and_not_connected) {
  pbl_settings_open_fake.return_val = -EIO;
  bool has_cap = app_session_has_capability(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert(!has_cap);
  pbl_test_assert_eq(pbl_settings_get_fake.call_count, 0);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 0);
}

PBL_TEST(app_session_capabilities, no_cache_file_but_connected) {
  pbl_settings_open_fake.return_val = -EIO;
  app_session_get_current_fake.return_val = s_fake_app_session;
  bool has_cap = app_session_has_capability(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert(has_cap);
  pbl_test_assert_eq(pbl_settings_get_fake.call_count, 0);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 0);
}

PBL_TEST(app_session_capabilities, cache_file_and_not_connected) {
  prv_set_cache(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  bool has_cap = app_session_has_capability(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert(has_cap);
  pbl_test_assert_eq(pbl_settings_get_fake.call_count, 1);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 1);
}

PBL_TEST(app_session_capabilities, cache_file_but_no_key_and_not_connected) {
  bool has_cap = app_session_has_capability(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert(!has_cap);
  pbl_test_assert_eq(pbl_settings_get_fake.call_count, 1);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 1);
}

PBL_TEST(app_session_capabilities, cache_file_and_connected_new_value) {
  prv_set_cache(PBL_PP_CAP_EXTENDED_NOTIFICATIONS);
  app_session_get_current_fake.return_val = s_fake_app_session;

  bool has_cap_infinite_log_dumping = app_session_has_capability(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert(has_cap_infinite_log_dumping);

  bool has_ext_notifications = app_session_has_capability(PBL_PP_CAP_EXTENDED_NOTIFICATIONS);
  pbl_test_assert(!has_ext_notifications);

  // Check that cache is re-written:
  pbl_test_assert(pbl_settings_set_fake.call_count > 0);
  pbl_test_assert_eq(s_set_value, s_live_capabilities);

  pbl_test_assert_eq(pbl_settings_get_fake.call_count, 2);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 2);
}

PBL_TEST(app_session_capabilities, cache_file_and_connected_same_value) {
  prv_set_cache(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  app_session_get_current_fake.return_val = s_fake_app_session;

  bool has_cap_infinite_log_dumping = app_session_has_capability(PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert(has_cap_infinite_log_dumping);

  // Check that cache is NOT re-written:
  pbl_test_assert_eq(pbl_settings_set_fake.call_count, 0);

  pbl_test_assert_eq(pbl_settings_get_fake.call_count, 1);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 1);
}

static void prv_read_cached_value(struct pbl_settings_file *file, void *val, size_t len) {
  memcpy(val, &s_get_value, len);
}

PBL_TEST(app_session_capabilities, upgrade_four_byte_cache) {
  app_session_capabilities_init();
  pbl_settings_rewrite_cb_t rewrite = pbl_settings_rewrite_fake.arg1_val;
  pbl_test_assert(rewrite);
  pbl_settings_read_val_fake.custom_fake = prv_read_cached_value;
  s_get_value = PBL_PP_CAP_CHAT_HISTORY | PBL_PP_CAP_EXTENDED_NOTIFICATIONS;
  struct pbl_settings_record record = {.key_len = sizeof(Uuid), .val_len = sizeof(uint32_t)};
  rewrite(nullptr, nullptr, &record, nullptr);
  pbl_test_assert_eq(pbl_settings_read_val_fake.arg2_val, sizeof(uint32_t));
  pbl_test_assert(s_set_value == PBL_PP_CAP_EXTENDED_NOTIFICATIONS);
  record.val_len = sizeof(uint64_t);
  rewrite(nullptr, nullptr, &record, nullptr);
  pbl_test_assert(s_set_value == s_get_value);
}
