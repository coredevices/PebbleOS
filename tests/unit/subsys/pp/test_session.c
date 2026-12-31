/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "pp_private.h"

#include <pbl/kernel/malloc.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/pp/transport.h>

#include <pbl_test.h>

// Fakes
///////////////////////////////////////////////////////////

#include <fake_kernel_malloc.h>
#include <fake_sys_work.h>

void pbl_pp_main_call(void (*fn)(void *data), void *data) {
  pbl_sys_work_call(fn, data);
}

static bool s_in_main;
bool pbl_pp_main_is_current(void) {
  return s_in_main;
}

static int s_version_request_count;
void pbl_pp__version_request(struct pbl_pp_session *session) {
  ++s_version_request_count;
}

void pbl_pp__receive_drop(struct pbl_pp_session *session) {
}

// Listener
///////////////////////////////////////////////////////////

static int s_listener_events[4];
static bool s_listener_saw_open_session;

static void prv_listener(struct pbl_pp_session *session, enum pbl_pp_session_event event,
                         void *user_data) {
  ++s_listener_events[event];
  s_listener_saw_open_session = (pbl_pp_session_get_transport(session) != nullptr);
}

PBL_PP_SESSION_LISTENER_DEFINE(test, prv_listener, nullptr);

// Transports
///////////////////////////////////////////////////////////

static int s_send_next_count;
static int s_close_count;
static struct pbl_pp_session *s_last_closed;
static int s_reset_count;

static void prv_send_next(struct pbl_pp_session *session) {
  ++s_send_next_count;
}

static void prv_close(struct pbl_pp_session *session) {
  ++s_close_count;
  s_last_closed = session;
  pbl_pp_session_close(session);
}

static void prv_reset(struct pbl_pp_session *session) {
  ++s_reset_count;
}

static struct pbl_bt_responsiveness_req s_req;
static int s_responsiveness_count;
static void prv_set_responsiveness(struct pbl_pp_session *session,
                                   struct pbl_bt_responsiveness_req *req,
                                   enum pbl_bt_response_time_state state,
                                   uint16_t max_period_secs) {
  ++s_responsiveness_count;
}

static const struct pbl_pp_transport s_gatt = {
  .name = "gatt",
  .priority = 2,
  .send_next = prv_send_next,
  .close = prv_close,
  .reset = prv_reset,
  .set_responsiveness = prv_set_responsiveness,
};

static const struct pbl_pp_transport s_console = {
  .name = "console",
  .priority = 1,
  .shared = true,
  .send_next = prv_send_next,
  .close = prv_close,
};

static const struct pbl_pp_transport s_qemu = {
  .name = "qemu",
  .priority = 0,
  .send_next = prv_send_next,
};

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(session) {
  fake_kernel_malloc_init();
  fake_kernel_malloc_mark();
  s_in_main = false;
  s_version_request_count = 0;
  memset(s_listener_events, 0, sizeof(s_listener_events));
  s_listener_saw_open_session = false;
  s_send_next_count = 0;
  s_close_count = 0;
  s_last_closed = nullptr;
  s_reset_count = 0;
  s_responsiveness_count = 0;
}

PBL_TEST_TEARDOWN(session) {
  fake_sys_work_callbacks_cleanup();
  fake_kernel_malloc_mark_assert_equal();
  fake_kernel_malloc_deinit();
}

PBL_TEST(session, disconnected_lookups_return_null) {
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), nullptr);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_app(), nullptr);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_transport(nullptr), nullptr);
}

PBL_TEST(session, basic_open_close) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_test_assert(session);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_transport(session), &s_gatt);
  pbl_test_assert_eq(s_version_request_count, 1);
  pbl_test_assert_eq(s_listener_events[PBL_PP_SESSION_OPENED], 1);

  pbl_pp_session_close(session);
  pbl_test_assert_eq(s_listener_events[PBL_PP_SESSION_CLOSED], 1);
  pbl_test_assert(s_listener_saw_open_session);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), nullptr);
}

PBL_TEST(session, last_system_session_wins) {
  struct pbl_pp_session *first = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_test_assert_eq(s_close_count, 0);

  struct pbl_pp_session *second = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_test_assert(second);
  pbl_test_assert_eq(s_close_count, 1);
  pbl_test_assert_ptr_eq(s_last_closed, first);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), second);

  pbl_pp_session_close(second);
}

PBL_TEST(session, shared_transport_does_not_close) {
  struct pbl_pp_session *gatt = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  struct pbl_pp_session *console = pbl_pp_session_open(&s_console, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert(console);
  pbl_test_assert_eq(s_close_count, 0);

  // A non-shared session opened after a shared one leaves it alone too.
  pbl_pp_session_close(gatt);
  gatt = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_test_assert(gatt);
  pbl_test_assert_eq(s_close_count, 0);

  pbl_pp_session_close(gatt);
  pbl_pp_session_close(console);
}

PBL_TEST(session, open_fails_if_system_session_cannot_be_closed) {
  struct pbl_pp_session *qemu = pbl_pp_session_open(&s_qemu, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert(qemu);

  pbl_test_assert_ptr_eq(pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM), nullptr);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), qemu);

  pbl_pp_session_close(qemu);
}

PBL_TEST(session, system_session_follows_priority) {
  struct pbl_pp_session *qemu = pbl_pp_session_open(&s_qemu, PBL_PP_DESTINATION_HYBRID);
  struct pbl_pp_session *console = pbl_pp_session_open(&s_console, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), console);

  pbl_pp_session_close(console);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), qemu);

  pbl_pp_session_close(qemu);
}

PBL_TEST(session, system_session_does_not_serve_apps) {
  struct pbl_pp_session *system = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);

  pbl_test_assert_ptr_eq(pbl_pp_session_get_app(), nullptr);

  pbl_pp_session_close(system);
}

PBL_TEST(session, hybrid_session_serves_apps) {
  struct pbl_pp_session *hybrid = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_HYBRID);

  pbl_test_assert_ptr_eq(pbl_pp_session_get_app(), hybrid);

  pbl_pp_session_close(hybrid);
}

PBL_TEST(session, app_session_follows_priority) {
  struct pbl_pp_session *gatt = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_HYBRID);
  struct pbl_pp_session *console = pbl_pp_session_open(&s_console, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_app(), gatt);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_system(), gatt);

  pbl_pp_session_close(gatt);
  pbl_test_assert_ptr_eq(pbl_pp_session_get_app(), console);

  pbl_pp_session_close(console);
}

PBL_TEST(session, send_next_deduping) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  fake_sys_work_callbacks_cleanup();

  for (int i = 0; i < 5; ++i) {
    pbl_pp_session_send_next(session);
    pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  }
  pbl_test_assert(pbl_pp__send_next_is_pending(session));
  pbl_test_assert_eq(s_send_next_count, 0);

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_eq(s_send_next_count, 1);
  pbl_test_assert(!pbl_pp__send_next_is_pending(session));

  pbl_pp_session_send_next(session);
  pbl_pp_session_send_next(session);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_send_next_count, 2);

  pbl_pp_session_close(session);
}

PBL_TEST(session, send_next_not_called_when_session_closed_in_mean_time) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  fake_sys_work_callbacks_cleanup();

  pbl_pp_session_send_next(session);
  pbl_pp_session_close(session);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_send_next_count, 0);
}

PBL_TEST(session, send_next_now_keeps_pending_flag) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  fake_sys_work_callbacks_cleanup();

  pbl_pp_session_send_next(session);
  pbl_test_assert(pbl_pp__send_next_is_pending(session));

  pbl_pp__send_next_now(session);
  pbl_test_assert_eq(s_send_next_count, 1);
  pbl_test_assert(pbl_pp__send_next_is_pending(session));

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(!pbl_pp__send_next_is_pending(session));
  pbl_test_assert_eq(s_send_next_count, 2);

  pbl_pp_session_close(session);
}

PBL_TEST(session, in_send_task) {
  s_in_main = true;
  pbl_test_assert(pbl_pp__in_send_task());
  s_in_main = false;
  pbl_test_assert(!pbl_pp__in_send_task());
}

PBL_TEST(session, reset) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_pp_session_reset(session);
  pbl_test_assert_eq(s_reset_count, 1);
  pbl_pp_session_close(session);

  // Closed sessions and transports without reset are ignored.
  pbl_pp_session_reset(session);
  pbl_test_assert_eq(s_reset_count, 1);

  session = pbl_pp_session_open(&s_qemu, PBL_PP_DESTINATION_SYSTEM);
  pbl_pp_session_reset(session);
  pbl_test_assert_eq(s_reset_count, 1);
  pbl_pp_session_close(session);
}

PBL_TEST(session, responsiveness) {
  struct pbl_pp_session *gatt = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  pbl_pp_session_set_responsiveness(gatt, &s_req, PBL_BT_RESPONSE_TIME_MIN, 10);
  pbl_test_assert_eq(s_responsiveness_count, 1);
  pbl_pp_session_close(gatt);

  // Transports without the notion ignore it.
  struct pbl_pp_session *qemu = pbl_pp_session_open(&s_qemu, PBL_PP_DESTINATION_SYSTEM);
  pbl_pp_session_set_responsiveness(qemu, &s_req, PBL_BT_RESPONSE_TIME_MIN, 10);
  pbl_test_assert_eq(s_responsiveness_count, 1);
  pbl_pp_session_close(qemu);

  pbl_pp_session_set_responsiveness(gatt, &s_req, PBL_BT_RESPONSE_TIME_MIN, 10);
  pbl_test_assert_eq(s_responsiveness_count, 1);
}

PBL_TEST(session, extended_capabilities) {
  static_assert(sizeof(enum pbl_pp_capability) == sizeof(uint32_t));
  static_assert(sizeof(enum pbl_pp_extended_capability) == sizeof(uint64_t));
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  const enum pbl_pp_extended_capability chat = PBL_PP_CAP_CHAT_HISTORY;
  pbl_pp_session_set_capabilities(session, (uint64_t)PBL_PP_CAP_TIME64 | chat);
  pbl_test_assert(pbl_pp_session_has_capability(session, PBL_PP_CAP_TIME64));
  pbl_test_assert(pbl_pp_session_has_extended_capability(session, chat));
  pbl_test_assert(pbl_pp_session_get_capabilities(session) == (UINT64_C(3) << 31));

  pbl_pp_session_set_capabilities(session, UINT32_MAX);
  pbl_test_assert(!pbl_pp_session_has_extended_capability(session, chat));
  pbl_pp_session_close(session);
}

PBL_TEST(session, capabilities) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);

  for (int i = 0; i < 32; ++i) {
    pbl_test_assert(!pbl_pp_session_has_capability(session, 1U << i));
  }
  pbl_test_assert_eq(s_listener_events[PBL_PP_SESSION_CAPABILITIES], 0);

  pbl_pp_session_set_capabilities(session, ~0U);
  pbl_test_assert_eq(s_listener_events[PBL_PP_SESSION_CAPABILITIES], 1);
  pbl_test_assert_eq(pbl_pp_session_get_capabilities(session), ~0U);
  for (int i = 0; i < 32; ++i) {
    pbl_test_assert(pbl_pp_session_has_capability(session, 1U << i));
  }

  pbl_pp_session_close(session);

  pbl_pp_session_set_capabilities(session, 0U);
  pbl_test_assert_eq(s_listener_events[PBL_PP_SESSION_CAPABILITIES], 1);
  pbl_test_assert_eq(pbl_pp_session_get_capabilities(session), 0U);
}

static int s_job_free_count;

static size_t prv_job_get_length(const struct pbl_pp_send_job *job) {
  return 1;
}

static void prv_job_free(struct pbl_pp_send_job *job) {
  ++s_job_free_count;
  pbl_free(job);
}

static const struct pbl_pp_send_job_api s_job_api = {
  .get_length = prv_job_get_length,
  .free = prv_job_free,
};

PBL_TEST(session, close_drops_send_queue) {
  struct pbl_pp_session *session = pbl_pp_session_open(&s_gatt, PBL_PP_DESTINATION_SYSTEM);
  s_job_free_count = 0;

  for (int i = 0; i < 2; ++i) {
    struct pbl_pp_send_job *job = pbl_malloc(sizeof(*job));
    *job = (struct pbl_pp_send_job){.api = &s_job_api};
    pbl_pp_send_job_submit(session, &job);
    pbl_test_assert(job);
  }
  pbl_test_assert_eq(pbl_pp_session_send_queue_length(session), 2);

  pbl_pp_session_close(session);
  pbl_test_assert_eq(s_job_free_count, 2);
}
