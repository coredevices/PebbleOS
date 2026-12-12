/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/section.h>
#include <pbl/pp/session.h>

#include <fff.h>
#include <pbl_test.h>

#define SESSION ((struct pbl_pp_session *)0x1234)

FAKE_VOID_FUNC(sys_pbl_analytics_timer_start, enum pbl_analytics_key);
FAKE_VOID_FUNC(sys_pbl_analytics_timer_stop, enum pbl_analytics_key);

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_pp_session_listener, pp_listeners);

static void prv_notify(enum pbl_pp_session_event event) {
  unsigned int n = 0U;

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_pp_session_listener, pp_listeners, l) {
    l->callback(SESSION, event, l->user_data);
    n++;
  }
  pbl_test_assert_eq(n, 1);
}

PBL_TEST_SETUP(pp_analytics) {
  RESET_FAKE(sys_pbl_analytics_timer_start);
  RESET_FAKE(sys_pbl_analytics_timer_stop);
  FFF_RESET_HISTORY();
}

PBL_TEST(pp_analytics, opened) {
  prv_notify(PBL_PP_SESSION_OPENED);
  pbl_test_assert_eq(sys_pbl_analytics_timer_start_fake.call_count, 2);
  pbl_test_assert_eq(sys_pbl_analytics_timer_start_fake.arg0_history[0],
                     PBL_ANALYTICS_KEY(connectivity_expected_time_ms));
  pbl_test_assert_eq(sys_pbl_analytics_timer_start_fake.arg0_history[1],
                     PBL_ANALYTICS_KEY(connectivity_connected_time_ms));
  pbl_test_assert_eq(sys_pbl_analytics_timer_stop_fake.call_count, 0);
}

PBL_TEST(pp_analytics, closed) {
  prv_notify(PBL_PP_SESSION_CLOSED);
  pbl_test_assert_eq(sys_pbl_analytics_timer_start_fake.call_count, 1);
  pbl_test_assert_eq(sys_pbl_analytics_timer_start_fake.arg0_val,
                     PBL_ANALYTICS_KEY(connectivity_expected_time_ms));
  pbl_test_assert_eq(sys_pbl_analytics_timer_stop_fake.call_count, 1);
  pbl_test_assert_eq(sys_pbl_analytics_timer_stop_fake.arg0_val,
                     PBL_ANALYTICS_KEY(connectivity_connected_time_ms));
}

PBL_TEST(pp_analytics, other_events) {
  prv_notify(PBL_PP_SESSION_CAPABILITIES);
  prv_notify(PBL_PP_SESSION_REMOTE_INFO);
  pbl_test_assert_eq(sys_pbl_analytics_timer_start_fake.call_count, 0);
  pbl_test_assert_eq(sys_pbl_analytics_timer_stop_fake.call_count, 0);
}
