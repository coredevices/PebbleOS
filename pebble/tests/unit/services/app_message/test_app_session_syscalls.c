/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pebble_tasks.h"
#include "stubs_kernel_syscall.h"

#include <pbl/bluetooth/responsiveness.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/app_message/app_message_internal.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/services/app_session.h>
#include <pebble/syscall/syscall.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(AppInstallId, app_manager_get_current_app_id);
FAKE_VOID_FUNC(app_install_mark_prioritized, AppInstallId, bool);
FAKE_VOID_FUNC(pbl_pp_session_set_responsiveness, struct pbl_pp_session *,
               struct pbl_bt_responsiveness_req *, enum pbl_bt_response_time_state, uint16_t);
FAKE_VALUE_FUNC(int, pbl_pp_send, struct pbl_pp_session *, uint16_t, const uint8_t *, size_t,
                uint32_t);
FAKE_VALUE_FUNC(bool, app_session_has_capability, enum pbl_pp_capability);
FAKE_VALUE_FUNC(bool, pbl_pp_session_has_capability, const struct pbl_pp_session *,
                enum pbl_pp_capability);
FAKE_VALUE_FUNC(struct pbl_pp_session *, pbl_pp_session_get_system);

#define FAKES(FAKE)                       \
  FAKE(app_manager_get_current_app_id)    \
  FAKE(app_install_mark_prioritized)      \
  FAKE(pbl_pp_session_set_responsiveness) \
  FAKE(pbl_pp_send)                       \
  FAKE(app_session_has_capability)        \
  FAKE(pbl_pp_session_has_capability)     \
  FAKE(pbl_pp_session_get_system)

static bool s_from_user;

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}

// The session serving the running app, if any. A session given by the app is replaced by it.
static struct pbl_pp_session *s_app_session;

void app_session_sanitize(struct pbl_pp_session **session) {
  *session = s_app_session;
}

static struct pbl_pp_session *const s_session = (struct pbl_pp_session *)0x5e55;
static const uint8_t s_data[] = {1, 2, 3};

PBL_TEST_SETUP(app_session_syscalls) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  stubs_syscall_init();
  stub_pebble_tasks_set_current(PebbleTask_App);
  s_from_user = true;
  s_app_session = s_session;
  app_manager_get_current_app_id_fake.return_val = 17;
}

PBL_TEST(app_session_syscalls, get_comm_session) {
  pbl_test_assert_ptr_eq(sys_app_pp_get_comm_session(), s_session);
  s_app_session = nullptr;
  pbl_test_assert_ptr_eq(sys_app_pp_get_comm_session(), nullptr);
}

PBL_TEST(app_session_syscalls, send) {
  pbl_test_assert(sys_app_pp_send_data(nullptr, APP_MESSAGE_ENDPOINT_ID, s_data, sizeof(s_data)));
  pbl_test_assert_eq(app_install_mark_prioritized_fake.arg0_val, 17);
  pbl_test_assert(app_install_mark_prioritized_fake.arg1_val);
  pbl_test_assert_ptr_eq(pbl_pp_session_set_responsiveness_fake.arg0_val, s_session);
  pbl_test_assert_eq(pbl_pp_session_set_responsiveness_fake.arg2_val, PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_ptr_eq(pbl_pp_send_fake.arg0_val, s_session);
  pbl_test_assert_eq(pbl_pp_send_fake.arg1_val, APP_MESSAGE_ENDPOINT_ID);
  pbl_test_assert_ptr_eq(pbl_pp_send_fake.arg2_val, s_data);
  pbl_test_assert_eq(pbl_pp_send_fake.arg3_val, sizeof(s_data));

  pbl_pp_send_fake.return_val = -5;
  pbl_test_assert(!sys_app_pp_send_data(nullptr, APP_MESSAGE_ENDPOINT_ID, s_data, sizeof(s_data)));
}

PBL_TEST(app_session_syscalls, send_without_session) {
  s_app_session = nullptr;
  pbl_test_assert(!sys_app_pp_send_data(s_session, APP_MESSAGE_ENDPOINT_ID, s_data, 3));
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}

PBL_TEST(app_session_syscalls, send_rejected) {
  // Only to the app message endpoint.
  pbl_test_assert_panic(sys_app_pp_send_data(nullptr, 0x10, s_data, sizeof(s_data)));
  assert_syscall_failed();

  // Only from the app.
  stubs_syscall_init();
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  pbl_test_assert_panic(
      sys_app_pp_send_data(nullptr, APP_MESSAGE_ENDPOINT_ID, s_data, sizeof(s_data)));
  assert_syscall_failed();

  // The data must be the caller's.
  stubs_syscall_init();
  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert_panic(sys_app_pp_send_data(nullptr, APP_MESSAGE_ENDPOINT_ID, nullptr, 3));
  assert_syscall_failed();
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);

  // Privileged callers are still held to the endpoint.
  stubs_syscall_init();
  s_from_user = false;
  stub_pebble_tasks_set_current(PebbleTask_Main);
  pbl_test_assert_panic(sys_app_pp_send_data(nullptr, 0x10, s_data, sizeof(s_data)));
  assert_syscall_failed();
  pbl_test_assert(sys_app_pp_send_data(nullptr, APP_MESSAGE_ENDPOINT_ID, s_data, sizeof(s_data)));
}

PBL_TEST(app_session_syscalls, capabilities) {
  app_session_has_capability_fake.return_val = true;
  pbl_test_assert(sys_app_pp_has_capability(PBL_PP_CAP_SMOOTH_FW_INSTALL_PROGRESS));
  pbl_test_assert_eq(app_session_has_capability_fake.arg0_val,
                     PBL_PP_CAP_SMOOTH_FW_INSTALL_PROGRESS);

  pbl_pp_session_get_system_fake.return_val = s_session;
  pbl_test_assert(!sys_system_pp_has_capability(PBL_PP_CAP_SMOOTH_FW_INSTALL_PROGRESS));
  pbl_pp_session_has_capability_fake.return_val = true;
  pbl_test_assert(sys_system_pp_has_capability(PBL_PP_CAP_SMOOTH_FW_INSTALL_PROGRESS));
  pbl_test_assert_ptr_eq(pbl_pp_session_has_capability_fake.arg0_val, s_session);
}
