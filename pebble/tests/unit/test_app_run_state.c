/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>

// #include <comm/remote.h>
#include <stdlib.h>

#include <pbl/kernel/compiler.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/util/list.h>

#include <pebble/process_management/app_run_state.h>

// Stubs
///////////////////////////////////////

// Fakes
///////////////////////////////////////
#include <fake_app_manager.h>
#include <fake_pebble_tasks.h>

// Structures
///////////////////////////////////////
typedef struct PBL_PACKED {
  uint8_t command;
  Uuid uuid;
} AppStateMessage;

struct pbl_pp_session {};

typedef struct PBL_PACKED {
  AppState state : 8;
  Uuid uuid;
} AppRunState;

// Globals
///////////////////////////////////////
struct pbl_pp_session *s_session = nullptr;

static uint8_t s_launcher_deprecated_messages = 0;

static uint8_t s_app_run_state_messages = 0;

static uint8_t s_free_count = 0;

static uint8_t s_malloc_count = 0;

static uint8_t s_app_state;

static uint64_t s_flags = 0;

static const Uuid s_app_uuid = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5};

// Helpers
///////////////////////////////////////
static void prv_set_remote_active(void) {
  static const int deadbeef = 0xdeadbeef;
  s_session = (void *)&deadbeef;
  s_flags = 0;
}

static void prv_set_expected(AppState app_state) {
  s_app_state = app_state;
}

static void prv_set_remote_capability(enum pbl_pp_capability c) {
  s_flags |= c;
}

bool pbl_pp_session_has_capability(const struct pbl_pp_session *session, enum pbl_pp_capability c) {
  return (s_flags & c) != 0;
}

void app_install_unmark_prioritized(const Uuid *uuid) {
  return;
}

bool app_install_is_app_running(AppInstallId id) {
  return true;
}

void app_install_mark_prioritized(AppInstallId install_id, bool can_expire) {
}

bool pbl_sys_work_call(void (*cb)(void *data), void *data) {
  cb(data);
  return true;
}

int app_cache_app_launched(AppInstallId id) {
  return 0;
}

void app_manager_put_launch_app_event(const AppLaunchEventConfig *config) {
  app_run_state_send_update(&app_manager_get_current_app_md()->uuid, RUNNING);
}

void process_manager_put_kill_process_event(PebbleTask task, bool gracefully) {
  app_run_state_send_update(&app_manager_get_current_app_md()->uuid, NOT_RUNNING);
}

bool process_manager_get_uuid(PebbleTask task, Uuid *uuid) {
  *uuid = app_manager_get_current_app_md()->uuid;
  return true;
}

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_session;
}

void launcher_app_message_send_app_state_deprecated(const Uuid *uuid, bool running) {
  s_launcher_deprecated_messages++;
  pbl_test_assert(running == (s_app_state == RUNNING ? true : false));
}

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  AppRunState *state = (AppRunState *)data;
  s_app_run_state_messages++;
  pbl_test_assert(state->state == s_app_state);
  return 0;
}

// Tests
///////////////////////////////////////

extern void app_run_state_protocol_msg_callback(struct pbl_pp_session *, const uint8_t *, size_t);

PBL_TEST_SETUP(app_run_state) {
  s_launcher_deprecated_messages = 0;
  s_app_run_state_messages = 0;
  s_session = nullptr;
  s_flags = 0;

  s_malloc_count = 0;
  s_free_count = 0;

  stub_app_init();
}

PBL_TEST_TEARDOWN(app_run_state) {
  // Always ensure that after any test, all malloc'd data has been freed
  pbl_test_assert_eq(s_malloc_count, s_free_count);
}

PBL_TEST(app_run_state, send_update) {
  // Tests that when app_run_state_send_update is called, that the proper
  // callback is triggered depending on the device / version
  app_run_state_send_update(&s_app_uuid, RUNNING);

  // When no remote is set, this should just not run
  pbl_test_assert_eq(s_launcher_deprecated_messages, 0);

  // Set the remote as being active
  prv_set_remote_active();
  stub_app_set_uuid(s_app_uuid);

  // When app_run_state is not supported, should use launcher_app_message
  prv_set_expected(RUNNING);
  app_run_state_send_update(&s_app_uuid, RUNNING);
  pbl_test_assert_eq(s_launcher_deprecated_messages, 1);

  // When app_run_state is supported, should use app_run_state
  prv_set_expected(NOT_RUNNING);
  prv_set_remote_capability(PBL_PP_CAP_RUN_STATE);
  app_run_state_send_update(&s_app_uuid, NOT_RUNNING);
  pbl_test_assert_eq(s_launcher_deprecated_messages, 1);
  pbl_test_assert_eq(s_app_run_state_messages, 1);

  // Changing the remote should change the flags and use launcher_app_message
  // if app_run_state not supported
  prv_set_remote_active();
  app_run_state_send_update(&s_app_uuid, NOT_RUNNING);
  pbl_test_assert_eq(s_launcher_deprecated_messages, 2);
  pbl_test_assert_eq(s_app_run_state_messages, 1);
}

PBL_TEST(app_run_state, protocol_msg_callback) {
  // Tests app_run_state_protocol_msg_callback which should take data
  // from a source and perform the appropriate command
  prv_set_remote_active();
  prv_set_remote_capability(PBL_PP_CAP_RUN_STATE);
  stub_app_set_uuid(s_app_uuid);
  stub_app_set_install_id(1337);

  struct pbl_pp_session session;
  AppStateMessage msg;

  msg.command = APP_RUN_STATE_INVALID_COMMAND;
  memcpy(&msg.uuid, &s_app_uuid, sizeof(s_app_uuid));

  app_run_state_protocol_msg_callback(&session, (uint8_t *)&msg, sizeof(msg));

  // This should be a noop since the key is invalid
  pbl_test_assert_eq(s_launcher_deprecated_messages, 0);
  pbl_test_assert_eq(s_app_run_state_messages, 0);

  AppRunStateCommand commands[] = {
    APP_RUN_STATE_INVALID_COMMAND, APP_RUN_STATE_RUN_COMMAND, APP_RUN_STATE_STOP_COMMAND,
    APP_RUN_STATE_STATUS_COMMAND
  };

  AppState expected[] = {RUNNING, RUNNING, NOT_RUNNING, RUNNING};

  // Since our version is >= 2.2, this should use the new endpoint
  // And check that we're getting back the right state
  for (int msg_count = 0; msg_count < 4; msg_count++) {
    msg.command = commands[msg_count];
    prv_set_expected(expected[msg_count]);
    app_run_state_protocol_msg_callback(&session, (uint8_t *)&msg, sizeof(msg));
    pbl_test_assert_eq(s_launcher_deprecated_messages, 0);
    pbl_test_assert_eq(s_app_run_state_messages, msg_count);
  }

  app_run_state_protocol_msg_callback(nullptr, (uint8_t *)&msg, sizeof(msg));

  pbl_test_assert_eq(s_launcher_deprecated_messages, 1);
}

PBL_TEST(app_run_state, protocol_msg_without_uuid) {
  prv_set_remote_active();
  prv_set_remote_capability(PBL_PP_CAP_RUN_STATE);
  stub_app_set_uuid(s_app_uuid);
  stub_app_set_install_id(1337);
  struct pbl_pp_session session;

  // In a heap block of its exact size, so that a read past the message is caught
  uint8_t *msg = malloc(1);

  // The status command needs no UUID, and is answered with the running app
  *msg = APP_RUN_STATE_STATUS_COMMAND;
  prv_set_expected(RUNNING);
  app_run_state_protocol_msg_callback(&session, msg, 1);
  pbl_test_assert_eq(s_app_run_state_messages, 1);

  // The others do, and are ignored without one
  *msg = APP_RUN_STATE_RUN_COMMAND;
  app_run_state_protocol_msg_callback(&session, msg, 1);
  *msg = APP_RUN_STATE_STOP_COMMAND;
  app_run_state_protocol_msg_callback(&session, msg, 1);
  pbl_test_assert_eq(s_app_run_state_messages, 1);
  pbl_test_assert_eq(s_launcher_deprecated_messages, 0);

  free(msg);
}
