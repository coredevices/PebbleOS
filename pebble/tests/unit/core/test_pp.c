/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/session.h>
#include <pbl/pp/transport.h>

#include <fake_kernel_malloc.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>

void main_work_call(CallbackEventCallback callback, void *data) {
  pbl_sys_work_call(callback, data);
}

bool launcher_task_is_current_task(void) {
  return false;
}

void pbl_pp__version_request(struct pbl_pp_session *session) {
}

void pbl_pp__receive_drop(struct pbl_pp_session *session) {
}

static int s_system_events_open;
static int s_system_events_closed;
static int s_app_events_open;
static int s_app_events_closed;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers != &comm_session_chan) {
    return;
  }
  const PebbleCommSessionEvent event = comm_session_event_unpack(data);
  const bool is_open = event.is_open;
  if (event.is_system) {
    is_open ? ++s_system_events_open : ++s_system_events_closed;
  } else {
    is_open ? ++s_app_events_open : ++s_app_events_closed;
  }
}

static void prv_send_next(struct pbl_pp_session *session) {
}

static void prv_close(struct pbl_pp_session *session) {
  pbl_pp_session_close(session);
}

static const struct pbl_pp_transport s_gatt = {
  .name = "gatt",
  .send_next = prv_send_next,
  .close = prv_close,
};

PBL_TEST_SETUP(pp) {
  fake_kernel_malloc_init();
  fake_kernel_malloc_mark();
  s_system_events_open = 0;
  s_system_events_closed = 0;
  s_app_events_open = 0;
  s_app_events_closed = 0;
}

PBL_TEST_TEARDOWN(pp) {
  fake_sys_work_callbacks_cleanup();
  fake_kernel_malloc_mark_assert_equal();
  fake_kernel_malloc_deinit();
}

PBL_TEST(pp, system_events) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), session);
  pbl_pp_session_close(session);

  pbl_test_assert_eq(s_system_events_open, 1);
  pbl_test_assert_eq(s_system_events_closed, 1);
  pbl_test_assert_eq(s_app_events_open, 0);
  pbl_test_assert_eq(s_app_events_closed, 0);
}

PBL_TEST(pp, hybrid_events) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), session);
  pbl_pp_session_close(session);

  pbl_test_assert_eq(s_system_events_open, 1);
  pbl_test_assert_eq(s_system_events_closed, 1);
  pbl_test_assert_eq(s_app_events_open, 1);
  pbl_test_assert_eq(s_app_events_closed, 1);
}
