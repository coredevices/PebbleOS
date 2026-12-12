/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_rtc.h>
#include <fake_work.h>
#include <nimble/nimble_npl.h>
#include <pbl_test.h>

static struct ble_npl_callout s_co;
static int s_num_events;

static void prv_event(struct ble_npl_event *ev) {
  s_num_events++;
}

PBL_TEST_SETUP(nimble_port) {
  fake_rtc_init(0, 0);
  fake_work_cleanup();
  s_num_events = 0;

  ble_npl_callout_init(&s_co, nullptr, prv_event, nullptr);
}

PBL_TEST_TEARDOWN(nimble_port) {
  ble_npl_callout_stop(&s_co);
}

PBL_TEST(nimble_port, callout_runs_its_event) {
  pbl_test_assert(!ble_npl_callout_is_active(&s_co));

  pbl_test_assert_eq(ble_npl_callout_reset(&s_co, 300), BLE_NPL_OK);
  pbl_test_assert(ble_npl_callout_is_active(&s_co));
  pbl_test_assert_eq(s_num_events, 0);

  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_num_events, 1);
  pbl_test_assert(!ble_npl_callout_is_active(&s_co));
}

PBL_TEST(nimble_port, stopped_callout_does_not_run) {
  pbl_test_assert_eq(ble_npl_callout_reset(&s_co, 300), BLE_NPL_OK);
  ble_npl_callout_stop(&s_co);

  pbl_test_assert(!ble_npl_callout_is_active(&s_co));
  pbl_test_assert(fake_work_get_next() == nullptr);
}

/* The host pulls its timer in when a timeout is due before the time this reports. */
PBL_TEST(nimble_port, callout_reports_when_it_expires) {
  fake_rtc_increment_ticks(5000);

  pbl_test_assert_eq(ble_npl_callout_reset(&s_co, 300), BLE_NPL_OK);
  pbl_test_assert_eq(ble_npl_callout_get_ticks(&s_co), ble_npl_time_get() + 300);

  fake_rtc_increment_ticks(100);
  pbl_test_assert((ble_npl_stime_t)(ble_npl_time_get() + 100 - ble_npl_callout_get_ticks(&s_co)) <
                  0);
  pbl_test_assert((ble_npl_stime_t)(ble_npl_time_get() + 250 - ble_npl_callout_get_ticks(&s_co)) >
                  0);
}
