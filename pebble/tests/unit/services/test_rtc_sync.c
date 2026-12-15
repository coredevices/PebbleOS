/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/rtc.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/section.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/protocol.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/services/clock.h>
#include <services/clock/rtc_sync.h>

DEFINE_FFF_GLOBALS;

PBL_LOG_MODULE_DEFINE(service_clock, PBL_LOG_LEVEL_DBG);

static const int s_rtc_dev;
const struct pbl_rtc *const RTC = (const struct pbl_rtc *)&s_rtc_dev;

FAKE_VALUE_FUNC(int, pbl_rtc_init, const struct pbl_rtc *);
FAKE_VALUE_FUNC(int, pbl_rtc_get_time, const struct pbl_rtc *, time_t *);
FAKE_VALUE_FUNC(int, pbl_rtc_set_time, const struct pbl_rtc *, time_t);
FAKE_VOID_FUNC(pbl_rtc_get_range, const struct pbl_rtc *, time_t *, time_t *);
FAKE_VOID_FUNC(pbl_realtime_set, time_t);
FAKE_VALUE_FUNC(uint64_t, pbl_realtime_ms);
FAKE_VOID_FUNC(pbl_wallclock_work_init, struct pbl_wallclock_work *, pbl_work_fn_t);
FAKE_VOID_FUNC(pbl_wallclock_work_start, struct pbl_workq *, struct pbl_wallclock_work *, uint32_t,
               uint32_t);

#define MIN_VALID_TIME 1262304000

static time_t s_rtc_time;

static int prv_get_time(const struct pbl_rtc *rtc, time_t *t) {
  *t = s_rtc_time;
  return 0;
}

static void prv_get_range(const struct pbl_rtc *rtc, time_t *min, time_t *max) {
  *min = 946684800;
  *max = 4102444799LL;
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_sys_off_handler, sys_off);

static int prv_run_sys_off(enum pbl_sys_off_mode mode) {
  int num_run = 0;
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_sys_off_handler, sys_off, h) {
    if (h->mode == mode) {
      h->handler(mode, h->user_data);
      num_run++;
    }
  }
  return num_run;
}

PBL_TEST_SETUP(rtc_sync) {
  RESET_FAKE(pbl_rtc_init);
  RESET_FAKE(pbl_rtc_get_time);
  RESET_FAKE(pbl_rtc_set_time);
  RESET_FAKE(pbl_rtc_get_range);
  RESET_FAKE(pbl_realtime_set);
  RESET_FAKE(pbl_realtime_ms);
  RESET_FAKE(pbl_wallclock_work_init);
  RESET_FAKE(pbl_wallclock_work_start);
  FFF_RESET_HISTORY();
  pbl_rtc_get_time_fake.custom_fake = prv_get_time;
  s_rtc_time = 1700000000;
}

PBL_TEST(rtc_sync, restore) {
  clock_restore_time();
  pbl_test_assert_ptr_eq(pbl_rtc_init_fake.arg0_val, RTC);
  pbl_test_assert_eq(pbl_realtime_set_fake.arg0_val, 1700000000);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.call_count, 0);
}

PBL_TEST(rtc_sync, restore_snaps_lost_time_forward) {
  s_rtc_time = 5;
  clock_restore_time();
  pbl_test_assert_eq(pbl_rtc_set_time_fake.arg1_val, MIN_VALID_TIME);
  pbl_test_assert_eq(pbl_realtime_set_fake.arg0_val, MIN_VALID_TIME);
}

PBL_TEST(rtc_sync, restore_resets_out_of_range_time) {
  s_rtc_time = PBL_PP_TIME64_MAX;
  clock_restore_time();
  pbl_test_assert_eq(pbl_realtime_set_fake.arg0_val, PBL_PP_TIME64_MAX);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.call_count, 0);

  s_rtc_time = INT64_MAX;
  clock_restore_time();
  pbl_test_assert_eq(pbl_rtc_set_time_fake.arg1_val, MIN_VALID_TIME);
  pbl_test_assert_eq(pbl_realtime_set_fake.arg0_val, MIN_VALID_TIME);
}

PBL_TEST(rtc_sync, restore_after_rtc_failure) {
  pbl_rtc_init_fake.return_val = -EIO;
  clock_restore_time();
  pbl_test_assert_eq(pbl_rtc_get_time_fake.call_count, 0);
  pbl_test_assert_eq(pbl_realtime_set_fake.arg0_val, MIN_VALID_TIME);

  pbl_rtc_init_fake.return_val = 0;
  pbl_rtc_get_time_fake.custom_fake = nullptr;
  pbl_rtc_get_time_fake.return_val = -EIO;
  clock_restore_time();
  pbl_test_assert_eq(pbl_realtime_set_fake.arg0_val, MIN_VALID_TIME);
}

PBL_TEST(rtc_sync, save_rounds_to_seconds) {
  pbl_realtime_ms_fake.return_val = 1700000000499ULL;
  rtc_sync_save();
  pbl_test_assert_eq(pbl_rtc_set_time_fake.arg1_val, 1700000000);

  pbl_realtime_ms_fake.return_val = 1700000000500ULL;
  pbl_rtc_set_time_fake.return_val = -EIO;
  rtc_sync_save();
  pbl_test_assert_eq(pbl_rtc_set_time_fake.arg1_val, 1700000001);
}

PBL_TEST(rtc_sync, range_writes_nothing) {
  time_t min;
  time_t max;

  pbl_rtc_get_range_fake.custom_fake = prv_get_range;
  rtc_sync_get_range(&min, &max);
  pbl_test_assert_ptr_eq(pbl_rtc_get_range_fake.arg0_val, RTC);
  pbl_test_assert_eq(min, 946684800);
  pbl_test_assert_eq(max, 4102444799LL);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.call_count, 0);
  pbl_test_assert_eq(pbl_realtime_set_fake.call_count, 0);
}

PBL_TEST(rtc_sync, periodic_save) {
  rtc_sync_start();
  pbl_test_assert_ptr_eq(pbl_wallclock_work_start_fake.arg0_val, &pbl_sys_workq_high);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.arg2_val, 1);
  pbl_test_assert_eq(pbl_wallclock_work_start_fake.arg3_val,
                     CONFIG_SERVICE_CLOCK_RTC_SAVE_INTERVAL);

  pbl_realtime_ms_fake.return_val = 1234000;
  struct pbl_wallclock_work *w = pbl_wallclock_work_init_fake.arg0_val;
  pbl_wallclock_work_init_fake.arg1_val(&w->work);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.arg1_val, 1234);
}

PBL_TEST(rtc_sync, saved_on_restart_and_power_off) {
  pbl_realtime_ms_fake.return_val = 42000;
  pbl_test_assert_eq(prv_run_sys_off(PBL_SYS_OFF_RESTART_PREPARE), 1);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.call_count, 1);
  pbl_test_assert_eq(prv_run_sys_off(PBL_SYS_OFF_POWER_OFF_PREPARE), 1);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.call_count, 2);
  pbl_test_assert_eq(pbl_rtc_set_time_fake.arg1_val, 42);
}
