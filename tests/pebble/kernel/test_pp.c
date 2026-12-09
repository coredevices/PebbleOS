/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/session.h>
#include <pbl/pp/transport.h>

#include <clar.h>
#include <fake_kernel_malloc.h>
#include <fake_sys_work.h>
#include <kernel/event_loop.h>
#include <kernel/events.h>

void launcher_task_add_callback(CallbackEventCallback callback, void *data) {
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

void event_put(PebbleEvent *event) {
  if (event->type != PEBBLE_COMM_SESSION_EVENT) {
    return;
  }
  const bool is_open = event->bluetooth.comm_session_event.is_open;
  if (event->bluetooth.comm_session_event.is_system) {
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

void test_pp__initialize(void) {
  fake_kernel_malloc_init();
  fake_kernel_malloc_mark();
  s_system_events_open = 0;
  s_system_events_closed = 0;
  s_app_events_open = 0;
  s_app_events_closed = 0;
}

void test_pp__cleanup(void) {
  fake_sys_work_callbacks_cleanup();
  fake_kernel_malloc_mark_assert_equal();
  fake_kernel_malloc_deinit();
}

void test_pp__system_events(void) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  cl_assert_equal_p(pbl_pp_session_get_system(), session);
  pbl_pp_session_close(session);

  cl_assert_equal_i(s_system_events_open, 1);
  cl_assert_equal_i(s_system_events_closed, 1);
  cl_assert_equal_i(s_app_events_open, 0);
  cl_assert_equal_i(s_app_events_closed, 0);
}

void test_pp__hybrid_events(void) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_HYBRID);
  cl_assert_equal_p(pbl_pp_session_get_system(), session);
  pbl_pp_session_close(session);

  cl_assert_equal_i(s_system_events_open, 1);
  cl_assert_equal_i(s_system_events_closed, 1);
  cl_assert_equal_i(s_app_events_open, 1);
  cl_assert_equal_i(s_app_events_closed, 1);
}
