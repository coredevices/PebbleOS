/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/cron/cron.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <clar.h>
#include <fake_rtc.h>
#include <fake_work.h>
#include <fff.h>
#include <pebble/services/time.h>

static uint32_t prv_wakeup_timeout_ms(void) {
  return fake_work_timeout_ms(fake_work_get_next());
}

// Tests
///////////////////////////////////////////////////////////
// Thursday 2015 Nov 12, 00:00:00 GMT
static const time_t s_2015_nov12_000000_gmt = 1447286400;
// Thursday 2015 Nov 12, 12:34:56 GMT
static const time_t s_2015_nov12_123456_gmt = 1447331696;
// Saturday 2015 Dec 19, 12:34:56 GMT
static const time_t s_2015_dec19_123456_gmt = 1450528496;

// DST points
static const time_t s_2015_nov20_020000_gmt = 1447984800;
static const time_t s_2015_dec20_020000_gmt = 1450576800;
static const TimezoneInfo s_timezone_gmt = {
  .tm_zone = "GMT",
  .dst_id = 0,
  .timezone_id = 0,
  .tm_gmtoff = 0,
  .dst_start = 0,
  .dst_end = 0,
};

void test_cron__initialize(void) {
  pbl_cron_init();
}

void test_cron__cleanup(void) {
  pbl_cron_deinit();
  fake_work_cleanup();
}

static TimezoneInfo g_timezone;
static void prv_set_rtc(time_t t, const TimezoneInfo *tz_info) {
  fake_rtc_init(0, t);
  g_timezone = *tz_info;
  time_util_update_timezone(&g_timezone, 0, 0);
}

static void prv_cron_callback(struct pbl_cron_job *job, void *data) {
  job->cb_data = (void *)((uintptr_t)data + 1);
}

static void prv_clock_change(int32_t time_diff, int32_t gmt_diff, bool dst_trans) {
  pbl_realtime_set(pbl_realtime() + time_diff);
  g_timezone.tm_gmtoff += gmt_diff;
  time_util_update_timezone(&g_timezone, 0, 0);
  pbl_cron_handle_clock_change(time_diff, gmt_diff, dst_trans);
}

void test_cron__timer_aligned_to_execute_second(void) {
  struct pbl_cron_job job = {
    .cb = prv_cron_callback,
    .minute = 45,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
  };
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);
  fake_rtc_increment_time_ms(750);

  const time_t execute_time = pbl_cron_job_schedule(&job);

  cl_assert_equal_i(execute_time, 1447332300);
  // 603250 ms away, plus the margin.
  cl_assert_equal_i(prv_wakeup_timeout_ms(), 603250 + 10);
  cl_assert(pbl_cron_job_unschedule(&job));
}

void test_cron__time_change_basic(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 45,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,

    .may_be_instant = true,

    .clock_change_tolerance = 0,
  };
  struct pbl_cron_job *job = &test_cron;
  time_t base = s_2015_nov12_123456_gmt;
  prv_set_rtc(base, &s_timezone_gmt);
  // 2015 Nov 12, 12:45:00
  int32_t target = 1447332300;

  pbl_cron_clear_all_jobs();
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);

  pbl_cron_job_schedule(job);
  cl_assert_equal_i((uintptr_t)job->cb_data, 0);
  cl_assert_equal_i(job->cached_execute_time, target);
  cl_assert_equal_i(pbl_cron_get_job_count(), 1);

  // Mutate the execute time to see if we actually effect change.
  job->cached_execute_time = UINT32_MAX;
  job->clock_change_tolerance = 10;
  prv_clock_change(0, 0, false);
  cl_assert_equal_i(job->cached_execute_time, UINT32_MAX);
  job->cached_execute_time = UINT32_MAX;
  prv_clock_change(0, 0, true);
  cl_assert_equal_i(job->cached_execute_time, target);
  job->cached_execute_time = UINT32_MAX;
  prv_clock_change(0, 1, false);
  target--; // adjust for GMT offset change
  cl_assert_equal_i(job->cached_execute_time, target);
  job->cached_execute_time = UINT32_MAX;
  prv_clock_change(0, 1, true);
  target--; // adjust for GMT offset change
  cl_assert_equal_i(job->cached_execute_time, target);

  job->cached_execute_time = UINT32_MAX;
  job->clock_change_tolerance = 0;
  prv_clock_change(0, 0, false);
  cl_assert_equal_i(job->cached_execute_time, target);

  job->cached_execute_time = UINT32_MAX;
  job->clock_change_tolerance = 0;
  prv_clock_change(1, 0, false);
  cl_assert_equal_i(job->cached_execute_time, target);

  job->cached_execute_time = UINT32_MAX;
  job->clock_change_tolerance = 1;
  prv_clock_change(0, 0, false);
  cl_assert_equal_i(job->cached_execute_time, UINT32_MAX);

  job->cached_execute_time = UINT32_MAX;
  job->clock_change_tolerance = 1;
  prv_clock_change(1, 0, false);
  cl_assert_equal_i(job->cached_execute_time, target);

  job->cached_execute_time = UINT32_MAX;
  job->clock_change_tolerance = UINT32_MAX;
  prv_clock_change(INT32_MAX, 0, false);
  cl_assert_equal_i(job->cached_execute_time, UINT32_MAX);

  pbl_cron_clear_all_jobs();
}

void test_cron__time_change_instant(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 35,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,

    .may_be_instant = true,

    .clock_change_tolerance = 0,
  };
  struct pbl_cron_job *job = &test_cron;
  time_t base = s_2015_nov12_123456_gmt;
  prv_set_rtc(base, &s_timezone_gmt);
  // 2015 Nov 12, 12:35:00
  int32_t target = 1447331700;

  pbl_cron_clear_all_jobs();
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);

  pbl_cron_job_schedule(job);
  cl_assert_equal_i((uintptr_t)job->cb_data, 0);
  cl_assert_equal_i(job->cached_execute_time, target);
  cl_assert_equal_i(pbl_cron_get_job_count(), 1);

  // Mutate the execute time to see if we actually effect change.
  job->clock_change_tolerance = 100;
  prv_clock_change(10, 0, false);
  cl_assert_equal_i((uintptr_t)job->cb_data, 1);
  cl_assert_equal_i(job->cached_execute_time, target);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);

  pbl_cron_clear_all_jobs();
}

static void prv_basic_test(const TimezoneInfo *tz_info, struct pbl_cron_job *job, time_t base,
                           time_t offset, time_t increment, int dst_type) {
  TimezoneInfo new_tz_info = *tz_info;
  switch (dst_type) {
    case 0:
      break;
    case 1:
      new_tz_info.dst_start = s_2015_nov20_020000_gmt;
      new_tz_info.dst_end = s_2015_dec20_020000_gmt;
      break;
    case 2:
      new_tz_info.dst_start = 1;
      new_tz_info.dst_end = INT32_MAX;
      break;
  }
  prv_set_rtc(base, &new_tz_info);

  pbl_cron_clear_all_jobs();
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);

  job->cb_data = (void *)0;

  pbl_cron_job_schedule(job);
  cl_assert_equal_i((uintptr_t)job->cb_data, 0);
  cl_assert_equal_i(job->cached_execute_time, base + offset);
  cl_assert_equal_i(pbl_cron_get_job_count(), 1);

  // Check that the timer doesn't fire early
  if (offset > 0) {
    fake_rtc_increment_time(increment - 1);
    pbl_cron_wakeup();
    cl_assert_equal_i((uintptr_t)job->cb_data, 0);
    cl_assert_equal_i(job->cached_execute_time, base + offset);
    cl_assert_equal_i(pbl_cron_get_job_count(), 1);
    fake_rtc_increment_time(1);
  } else {
    fake_rtc_increment_time(increment);
  }

  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job->cb_data, 1);
  cl_assert_equal_i(job->cached_execute_time, base + offset);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_cron__1_basic(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,

    .may_be_instant = true,
  };

  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, 0, 0, 0);
}

void test_cron__4_basic(void) {
  struct pbl_cron_job test_cron[4] = {
    {
      .cb = prv_cron_callback,
      .cb_data = (void *)0,

      .minute = 45,
      .hour = PBL_CRON_HOUR_ANY,
      .mday = PBL_CRON_MDAY_ANY,
      .month = PBL_CRON_MONTH_ANY,

      .may_be_instant = true,
    },
    {
      .cb = prv_cron_callback,
      .cb_data = (void *)0,

      .minute = PBL_CRON_MINUTE_ANY,
      .hour = 13,
      .mday = PBL_CRON_MDAY_ANY,
      .month = PBL_CRON_MONTH_ANY,

      .may_be_instant = true,
    },
    {
      .cb = prv_cron_callback,
      .cb_data = (void *)0,

      .minute = PBL_CRON_MINUTE_ANY,
      .hour = PBL_CRON_HOUR_ANY,
      .mday = 12,
      .month = PBL_CRON_MONTH_ANY,

      .may_be_instant = true,
    },
    {
      .cb = prv_cron_callback,
      .cb_data = (void *)0,

      .minute = PBL_CRON_MINUTE_ANY,
      .hour = PBL_CRON_HOUR_ANY,
      .mday = PBL_CRON_MDAY_ANY,
      .month = 11,

      .may_be_instant = true,
    },
  };
  int timestamps[4] = {
    1447332300, // 2015 Nov 12, 12:45:00 GMT
    1447333200, // 2015 Nov 12, 13:00:00 GMT
    1447372800, // 2015 Nov 13, 00:00:00 GMT
    1448928000, // 2015 Dec  1, 00:00:00 GMT
  };

  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  pbl_cron_clear_all_jobs();
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);

  // Add the jobs in reverse order to make sure they add properly.
  for (int i = 0; i < 4; i++) {
    struct pbl_cron_job *job = &test_cron[4 - i - 1];
    pbl_cron_job_schedule(job);
    cl_assert_equal_i((uintptr_t)job->cb_data, 0);
    cl_assert_equal_i(job->cached_execute_time, timestamps[4 - i - 1]);
    cl_assert_equal_i(pbl_cron_get_job_count(), i + 1);
  }

  time_t left = s_2015_nov12_123456_gmt;
  for (int i = 0; i < 4; i++) {
    fake_rtc_increment_time(timestamps[i] - left);
    left = timestamps[i];
    pbl_cron_wakeup();
    cl_assert_equal_i(pbl_cron_get_job_count(), 4 - i - 1);
    for (int l = 0; l < 4; l++) {
      cl_assert_equal_i((uintptr_t)test_cron[l].cb_data, i >= l ? 1 : 0);
    }
  }
}

void test_cron__already_elapsed(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,

    .may_be_instant = true,
  };

  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, 0, PBL_SEC_PER_MIN, 0);
}

struct {
  int month, mday, hour, minute;
  int8_t wday;
  time_t dest_time;
} s_cron_test_info[] = {
  //////// 'future' time finding
  // minute
  // 2015 Nov 12, 12:45:00
  {-1, -1, -1, 45, PBL_CRON_WDAY_ANY, 1447332300},
  // hour
  // 2015 Nov 12, 13:00:00
  {-1, -1, 13, -1, PBL_CRON_WDAY_ANY, 1447333200},
  // hour+minute
  // 2015 Nov 12, 13:45:00
  {-1, -1, 13, 45, PBL_CRON_WDAY_ANY, 1447335900},
  // mday
  // 2015 Nov 13, 00:00:00
  {-1, 12, -1, -1, PBL_CRON_WDAY_ANY, 1447372800},
  // mday+minute
  // 2015 Nov 13, 00:45:00
  {-1, 12, -1, 45, PBL_CRON_WDAY_ANY, 1447375500},
  // mday+hour
  // 2015 Nov 13, 13:00:00
  {-1, 12, 13, -1, PBL_CRON_WDAY_ANY, 1447419600},
  // mday+hour+minute
  // 2015 Nov 13, 13:45:00
  {-1, 12, 13, 45, PBL_CRON_WDAY_ANY, 1447422300},
  // month
  // 2015 Dec  1, 00:00:00
  {11, -1, -1, -1, PBL_CRON_WDAY_ANY, 1448928000},
  // month+minute
  // 2015 Dec  1, 00:45:00
  {11, -1, -1, 45, PBL_CRON_WDAY_ANY, 1448930700},
  // month+hour
  // 2015 Dec  1, 13:00:00
  {11, -1, 13, -1, PBL_CRON_WDAY_ANY, 1448974800},
  // month+hour+minute
  // 2015 Dec  1, 13:45:00
  {11, -1, 13, 45, PBL_CRON_WDAY_ANY, 1448977500},
  // month+mday
  // 2015 Dec 13, 00:00:00
  {11, 12, -1, -1, PBL_CRON_WDAY_ANY, 1449964800},
  // month+mday+minute
  // 2015 Dec 13, 00:45:00
  {11, 12, -1, 45, PBL_CRON_WDAY_ANY, 1449967500},
  // month+mday+hour
  // 2015 Dec 13, 13:00:00
  {11, 12, 13, -1, PBL_CRON_WDAY_ANY, 1450011600},
  // month+mday+hour+minute
  // 2015 Dec 13, 13:45:00
  {11, 12, 13, 45, PBL_CRON_WDAY_ANY, 1450014300},

  //////// 'past' time finding
  // minute
  // 2015 Nov 12, 13:23:00
  {-1, -1, -1, 23, PBL_CRON_WDAY_ANY, 1447334580},
  // hour
  // 2015 Nov 13, 11:00:00
  {-1, -1, 11, -1, PBL_CRON_WDAY_ANY, 1447412400},
  // day
  // 2015 Dec 11, 00:00:00
  {-1, 10, -1, -1, PBL_CRON_WDAY_ANY, 1449792000},
  // month
  // 2016 Oct  1, 00:00:00
  {9, -1, -1, -1, PBL_CRON_WDAY_ANY, 1475280000},
  // month+hour
  // 2016 Oct  1, 12:00:00
  {9, -1, 12, -1, PBL_CRON_WDAY_ANY, 1475323200},

  //////// wday time finding
  // now, -Th
  // 2015 Nov 13, 00:00:00
  {-1, -1, -1, -1, PBL_CRON_WDAY_ANY & ~PBL_CRON_WDAY_THURSDAY, 1447372800},
  // now, -Th-Fr
  // 2015 Nov 14, 00:00:00
  {-1, -1, -1, -1, PBL_CRON_WDAY_ANY & ~(PBL_CRON_WDAY_THURSDAY | PBL_CRON_WDAY_FRIDAY),
   1447459200},
  // now, -Th-Fr-Sa
  // 2015 Nov 15, 00:00:00
  {-1, -1, -1, -1,
   PBL_CRON_WDAY_ANY & ~(PBL_CRON_WDAY_THURSDAY | PBL_CRON_WDAY_FRIDAY | PBL_CRON_WDAY_SATURDAY),
   1447545600},
  // now, -Th-Fr-Sa-Su
  // 2015 Nov 16, 00:00:00
  {-1, -1, -1, -1, PBL_CRON_WDAY_MONDAY | PBL_CRON_WDAY_TUESDAY | PBL_CRON_WDAY_WEDNESDAY,
   1447632000},
  // now, -Th-Fr-Sa-Su-Mo
  // 2015 Nov 17, 00:00:00
  {-1, -1, -1, -1, PBL_CRON_WDAY_TUESDAY | PBL_CRON_WDAY_WEDNESDAY, 1447718400},
  // now, -Th-Fr-Sa-Su-Mo-Tu
  // 2015 Nov 18, 00:00:00
  {-1, -1, -1, -1, PBL_CRON_WDAY_WEDNESDAY, 1447804800},
  // now, -We
  // now
  {-1, -1, -1, -1, PBL_CRON_WDAY_ANY & ~PBL_CRON_WDAY_WEDNESDAY, s_2015_nov12_123456_gmt},
  // now, wday=0
  // now
  {-1, -1, -1, -1, 0, s_2015_nov12_123456_gmt},

  //////// wday+ time finding
  // 19th, -Th
  // 2015 Nov 20, 00:00:00
  {-1, 18, -1, -1, PBL_CRON_WDAY_ANY & ~PBL_CRON_WDAY_THURSDAY, 1447977600},
  // Dec, -Tu
  // 2015 Dec  2, 00:00:00
  {11, -1, -1, -1, PBL_CRON_WDAY_ANY & ~PBL_CRON_WDAY_TUESDAY, 1449014400},

  //////// 'bogus' time finding
  // minute
  // 2015 Nov 12, 12:60:00 = 2015 Nov 12, 13:00:00
  {-1, -1, -1, 60, PBL_CRON_WDAY_ANY, 1447333200},
  // hour
  // 2015 Nov 12, 24:00:00 = 2015 Nov 13, 00:00:00
  {-1, -1, 24, -1, PBL_CRON_WDAY_ANY, 1447372800},
  // mday
  // 2015 Nov 33, 00:00:00 = 2015 Dec  3, 00:00:00
  {-1, 32, -1, -1, PBL_CRON_WDAY_ANY, 1449100800},
  // month
  // 2015 Month13 1, 00:00:00 = 2016 Jan  1, 00:00:00
  {12, -1, -1, -1, PBL_CRON_WDAY_ANY, 1451606400},

  // Sentinel
  {0, 0, 0, 0, 0, 0},
};

void test_cron__simples(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,

    .may_be_instant = true,
  };
  for (int i = 0;; i++) {
    if (s_cron_test_info[i].dest_time == 0) {
      break;
    }
    test_cron.minute = s_cron_test_info[i].minute;
    test_cron.hour = s_cron_test_info[i].hour;
    test_cron.mday = s_cron_test_info[i].mday;
    test_cron.month = s_cron_test_info[i].month;
    test_cron.wday = s_cron_test_info[i].wday;
    time_t base = s_2015_nov12_123456_gmt;
    time_t advance = s_cron_test_info[i].dest_time - base;
    // DST off
    prv_basic_test(&s_timezone_gmt, &test_cron, base, advance, advance, 0);
    // DST on
    base -= PBL_SEC_PER_HOUR;
    prv_basic_test(&s_timezone_gmt, &test_cron, base, advance, advance, 2);
  }
}

void test_cron__dst_simple_to(void) {
  // Nov 21st, 01:00:00 local
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 0,
    .hour = 1,
    .mday = 20,
    .month = 10,

    .may_be_instant = true,
  };
  // 2015 Nov 21, 00:00:00 GMT
  const time_t advance = 1448064000 - s_2015_nov12_123456_gmt;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, advance, advance, 1);
}

void test_cron__dst_simple_from(void) {
  // Dec 21st, 01:00:00 local
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 0,
    .hour = 1,
    .mday = 20,
    .month = 11,

    .may_be_instant = true,
  };
  // 2015 Dec 21, 01:00:00 GMT
  const time_t advance = 1450659600 - s_2015_dec19_123456_gmt;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_dec19_123456_gmt, advance, advance, 1);
}

void test_cron__dst_rollover_to(void) {
  // Nov 20th, 03:00:00 local
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 0,
    .hour = 3,
    .mday = 19,
    .month = 10,

    .may_be_instant = true,
  };
  // 2015 Nov 20, 02:00:00 GMT
  const time_t advance = 1447984800 - s_2015_nov12_123456_gmt;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, advance, advance, 1);
}

void test_cron__dst_rollover_from(void) {
  // Dec 20th, 02:00:00 local
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 0,
    .hour = 2,
    .mday = 19,
    .month = 11,

    .may_be_instant = true,
  };
  // 2015 Dec 20, 02:00:00 GMT
  time_t advance = 1450576800 - s_2015_dec19_123456_gmt;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_dec19_123456_gmt, advance, advance, 1);
}

void test_cron__dst_hole_to(void) {
  // NOTE: This behavior is SUPER weird, and it could change in the future.
  // A failure in this test is not necessarily a problem.

  // Nov 20th, 02:30:00 local
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 2,
    .mday = 19,
    .month = 10,

    .may_be_instant = true,
  };
  // 2015 Nov 20, 02:00:00 GMT (DST start)
  const time_t advance = 1447984800 - s_2015_nov12_123456_gmt;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, advance, advance, 1);
}

void test_cron__dst_hole_from(void) {
  // NOTE: This behavior is SUPER weird, and it could change in the future.
  // A failure in this test is not necessarily a problem.

  // Dec 20th, 01:30:00 local
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 1,
    .mday = 19,
    .month = 11,

    .may_be_instant = true,
  };
  // 2015 Dec 20, 00:30:00 GMT (the 'first' 1:30)
  const time_t advance = 1450571400 - s_2015_nov12_123456_gmt;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, advance, advance, 1);
}

static void prv_counting_cb(struct pbl_cron_job *job, void *cb_data) {
  static int s_counter = 0;
  job->cb_data = (void *)((uintptr_t)++s_counter);
}

#define CRON_JOB(min, hr, day, mo, callback) \
  {                                          \
    .cb = callback,                          \
    .cb_data = (void *)0,                    \
    .minute = min,                           \
    .hour = hr,                              \
    .mday = day,                             \
    .month = mo,                             \
    .may_be_instant = true,                  \
  },

void test_cron__scheduled_after(void) {
  struct pbl_cron_job jobs[] = {
    CRON_JOB(PBL_CRON_MINUTE_ANY, PBL_CRON_HOUR_ANY, PBL_CRON_MDAY_ANY, PBL_CRON_MONTH_ANY,
             prv_counting_cb) CRON_JOB(PBL_CRON_MINUTE_ANY, PBL_CRON_HOUR_ANY, PBL_CRON_MDAY_ANY,
                                       PBL_CRON_MONTH_ANY, prv_cron_callback)
        CRON_JOB(1, PBL_CRON_HOUR_ANY, PBL_CRON_MDAY_ANY, PBL_CRON_MONTH_ANY, prv_cron_callback)
            CRON_JOB(3, PBL_CRON_HOUR_ANY, PBL_CRON_MDAY_ANY, PBL_CRON_MONTH_ANY, prv_cron_callback)
                CRON_JOB(10, PBL_CRON_HOUR_ANY, 1, PBL_CRON_MONTH_ANY, prv_cron_callback) CRON_JOB(
                    25, PBL_CRON_HOUR_ANY, PBL_CRON_MDAY_ANY, PBL_CRON_MONTH_ANY, prv_cron_callback)
                    CRON_JOB(55, 1, PBL_CRON_MDAY_ANY, PBL_CRON_MONTH_ANY, prv_cron_callback)
                        CRON_JOB(PBL_CRON_MINUTE_ANY, PBL_CRON_HOUR_ANY, 1, PBL_CRON_MONTH_ANY,
                                 prv_cron_callback)
  };

  struct pbl_cron_job new_job = {
    .cb = prv_counting_cb,
    .cb_data = (void *)0,
  };

  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  pbl_cron_clear_all_jobs();
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);

  for (int i = 0; i < PBL_ARRAY_SIZE(jobs); ++i) {
    pbl_cron_job_schedule(&jobs[i]);
  }
  pbl_cron_job_schedule_after(&jobs[0], &new_job);

  cl_assert_equal_i((uintptr_t)jobs[0].cb_data, 0);
  cl_assert_equal_i((uintptr_t)new_job.cb_data, 0);
  cl_assert_equal_i(pbl_cron_get_job_count(), PBL_ARRAY_SIZE(jobs) + 1);

  fake_rtc_increment_time(0);

  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)jobs[0].cb_data, 1);
  cl_assert_equal_i((uintptr_t)new_job.cb_data, 2);
  cl_assert_equal_i(pbl_cron_get_job_count(), 6);

  fake_rtc_increment_time(PBL_SEC_PER_DAY * 60);
  pbl_cron_wakeup();
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_cron__offset_negative_seconds_one_wday(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 0,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = -PBL_SEC_PER_DAY,

    .wday = PBL_CRON_WDAY_FRIDAY,
    .may_be_instant = false,
  };

  const time_t advance = 30 * PBL_SEC_PER_MIN;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_000000_gmt, advance, advance, 1);
}

void test_cron__offset_negative_seconds_any_day(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 0,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = -PBL_SEC_PER_DAY,

    .may_be_instant = false,
  };

  const time_t advance = 30 * PBL_SEC_PER_MIN;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_000000_gmt, advance, advance, 1);
}

void test_cron__offset_positive_seconds_one_wday(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 0,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = PBL_SEC_PER_DAY,

    .wday = PBL_CRON_WDAY_THURSDAY,
    .may_be_instant = false,
  };

  const time_t advance = 30 * PBL_SEC_PER_MIN + PBL_SEC_PER_DAY;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_000000_gmt, advance, advance, 1);
}

void test_cron__offset_positive_seconds_any_day(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 0,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = PBL_SEC_PER_DAY,

    .may_be_instant = false,
  };

  const time_t advance = 30 * PBL_SEC_PER_MIN;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_000000_gmt, advance, advance, 1);
}

void test_cron__offset_negative_seconds_every_second(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = -PBL_SEC_PER_MIN,

    .may_be_instant = true,
  };

  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, 0, 0, 0);
}

void test_cron__offset_positive_seconds_every_second(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = PBL_SEC_PER_MIN,

    .may_be_instant = true,
  };

  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_123456_gmt, 0, 0, 0);
}

void test_cron__offset_negative_seconds_any_day_dst(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 1,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = -30 * PBL_SEC_PER_MIN,

    .may_be_instant = false,
  };

  const time_t advance = PBL_SEC_PER_DAY;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_000000_gmt, advance, advance, 2);
}

void test_cron__offset_positive_seconds_any_day_dst(void) {
  struct pbl_cron_job test_cron = {
    .cb = prv_cron_callback,
    .cb_data = (void *)0,

    .minute = 30,
    .hour = 0,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .offset_seconds = 30 * PBL_SEC_PER_MIN,

    .may_be_instant = false,
  };

  const time_t advance = PBL_SEC_PER_DAY;
  prv_basic_test(&s_timezone_gmt, &test_cron, s_2015_nov12_000000_gmt, advance, advance, 2);
}

static const TimezoneInfo s_timezone_plus_one = {
  .tm_zone = "CET",
  .dst_id = 0,
  .timezone_id = 1,
  .tm_gmtoff = 3600,
  .dst_start = 0,
  .dst_end = 0,
};

void test_cron__schedule_at_fires_at_the_time(void) {
  struct pbl_cron_job job = {.cb = prv_cron_callback};
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 100);
  cl_assert_equal_i(job.cached_execute_time, s_2015_nov12_123456_gmt + 100);
  cl_assert_equal_i(prv_wakeup_timeout_ms(), 100000 + 10);

  // The timer expiring early re-arms for what is left.
  fake_rtc_increment_time(99);
  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job.cb_data, 0);
  cl_assert_equal_i(prv_wakeup_timeout_ms(), 1000 + 10);

  fake_rtc_increment_time(1);
  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job.cb_data, 1);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_cron__schedule_at_ignores_time_zone_changes(void) {
  struct pbl_cron_job job = {.cb = prv_cron_callback};
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_plus_one);

  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 3600);
  prv_clock_change(0, -3600, true);
  cl_assert_equal_i(job.cached_execute_time, s_2015_nov12_123456_gmt + 3600);
  cl_assert_equal_i(pbl_cron_get_job_count(), 1);
  pbl_cron_job_unschedule(&job);
}

void test_cron__schedule_at_runs_when_the_clock_passes_it(void) {
  struct pbl_cron_job job = {.cb = prv_cron_callback};
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 3600);
  prv_clock_change(2 * 3600, 0, false);
  cl_assert_equal_i((uintptr_t)job.cb_data, 1);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_cron__schedule_at_reschedules(void) {
  struct pbl_cron_job late = {.cb = prv_cron_callback};
  struct pbl_cron_job job = {.cb = prv_cron_callback};
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  pbl_cron_job_schedule_at(&late, s_2015_nov12_123456_gmt + 50);
  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 100);
  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 10);
  cl_assert_equal_i(pbl_cron_get_job_count(), 2);
  cl_assert_equal_i(pbl_cron_get_next_execute_time(), s_2015_nov12_123456_gmt + 10);

  fake_rtc_increment_time(10);
  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job.cb_data, 1);
  cl_assert_equal_i((uintptr_t)late.cb_data, 0);
  cl_assert(pbl_cron_job_unschedule(&late));
}

void test_cron__clock_correction_runs_due_jobs(void) {
  struct pbl_cron_job job = {.cb = prv_cron_callback};
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 5);
  pbl_realtime_set(pbl_realtime() + 10);
  pbl_cron_handle_clock_correction();
  cl_assert_equal_i((uintptr_t)job.cb_data, 1);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_cron__clock_correction_keeps_execute_times(void) {
  struct pbl_cron_job job = {
    .cb = prv_cron_callback,
    .minute = 45,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
  };
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  const time_t execute_time = pbl_cron_job_schedule(&job);
  pbl_realtime_set(pbl_realtime() + 10);
  pbl_cron_handle_clock_correction();
  cl_assert_equal_i(job.cached_execute_time, execute_time);
  cl_assert_equal_i((uintptr_t)job.cb_data, 0);
  cl_assert(pbl_cron_job_unschedule(&job));
}

// Europe/Vienna in 2026: CET (+1), CEST (+2) from 2026-03-29 01:00 UTC to
// 2026-10-25 01:00 UTC. At the end the clocks go 03:00 CEST -> 02:00 CET, so
// local 02:00-02:59 happens twice.
static const time_t s_2026_oct25_010000_gmt = 1792890000;
static const TimezoneInfo s_timezone_vienna = {
  .tm_zone = "CE*T",
  .dst_id = 1,
  .timezone_id = 2,
  .tm_gmtoff = 3600,
  .dst_start = 1774746000,
  .dst_end = 1792890000,
};

void test_cron__dst_end_overlap_minute_job_keeps_cadence(void) {
  struct pbl_cron_job job = {
    .cb = prv_cron_callback,
    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
  };
  const time_t dst_end = s_2026_oct25_010000_gmt;

  // 02:30:00 CEST, the first pass through the repeated hour: next minute is 02:31 CEST.
  prv_set_rtc(dst_end - 30 * PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end - 29 * PBL_SEC_PER_MIN);

  // 02:59:00 CEST: next minute is the transition itself, shown as 02:00 CET.
  prv_set_rtc(dst_end - PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end);

  // At the transition instant (02:00:00 CET): next minute is 02:01 CET, not now.
  prv_set_rtc(dst_end, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + PBL_SEC_PER_MIN);

  // 02:30:00 CET, the second pass: next minute is 02:31 CET, not the CEST one.
  prv_set_rtc(dst_end + 30 * PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + 31 * PBL_SEC_PER_MIN);
  cl_assert(pbl_cron_job_unschedule(&job));
}

void test_cron__dst_end_overlap_minute_job_fires_across_transition(void) {
  struct pbl_cron_job job = {
    .cb = prv_cron_callback,
    .minute = PBL_CRON_MINUTE_ANY,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
  };
  const time_t dst_end = s_2026_oct25_010000_gmt;

  // 02:59 CEST -> fires at the transition.
  prv_set_rtc(dst_end - PBL_SEC_PER_MIN, &s_timezone_vienna);
  pbl_cron_job_schedule(&job);
  fake_rtc_increment_time(PBL_SEC_PER_MIN);
  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job.cb_data, 1);

  // Rescheduled for 02:01 CET; the DST clock-change recompute leaves that alone.
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + PBL_SEC_PER_MIN);
  prv_clock_change(0, 0, true);
  cl_assert_equal_i(job.cached_execute_time, dst_end + PBL_SEC_PER_MIN);
  cl_assert_equal_i((uintptr_t)job.cb_data, 1);

  fake_rtc_increment_time(PBL_SEC_PER_MIN);
  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job.cb_data, 2);
  cl_assert_equal_i(pbl_cron_get_job_count(), 0);
}

void test_cron__dst_end_overlap_hourly_job_runs_in_both_hours(void) {
  struct pbl_cron_job job = {
    .cb = prv_cron_callback,
    .minute = 30,
    .hour = PBL_CRON_HOUR_ANY,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
  };
  const time_t dst_end = s_2026_oct25_010000_gmt;

  // 02:00 CEST: due at 02:30 CEST.
  prv_set_rtc(dst_end - PBL_SEC_PER_HOUR, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end - 30 * PBL_SEC_PER_MIN);

  // 02:00 CET: due again at 02:30 CET.
  prv_set_rtc(dst_end, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + 30 * PBL_SEC_PER_MIN);

  // Top of the hour from 02:30 CEST: the transition instant shows as 02:00 CET.
  job.minute = 0;
  prv_set_rtc(dst_end - 30 * PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end);

  // Scheduled at the transition instant itself, it must not fire right now again.
  prv_set_rtc(dst_end, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + PBL_SEC_PER_HOUR);
  cl_assert(pbl_cron_job_unschedule(&job));
}

void test_cron__dst_end_overlap_fixed_hour_job_fires_once(void) {
  struct pbl_cron_job job = {
    .cb = prv_cron_callback,
    .minute = 45,
    .hour = 2,
    .mday = PBL_CRON_MDAY_ANY,
    .month = PBL_CRON_MONTH_ANY,
    .may_be_instant = true,
  };
  const time_t dst_end = s_2026_oct25_010000_gmt;

  // An alarm at 02:45 rings at the second 02:45 whether set before or after the transition, so
  // the clock-change recompute at the transition cannot make it ring twice.
  prv_set_rtc(dst_end - 30 * PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + 45 * PBL_SEC_PER_MIN);
  prv_set_rtc(dst_end + 30 * PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + 45 * PBL_SEC_PER_MIN);

  // 03:00 local only exists once, as CET.
  job.minute = 0;
  job.hour = 3;
  prv_set_rtc(dst_end - 30 * PBL_SEC_PER_MIN, &s_timezone_vienna);
  cl_assert_equal_i(pbl_cron_job_schedule(&job), dst_end + PBL_SEC_PER_HOUR);
  cl_assert(pbl_cron_job_unschedule(&job));
}

void test_cron__far_job_arms_a_delay_that_fits(void) {
  struct pbl_cron_job job = {.cb = prv_cron_callback};
  prv_set_rtc(s_2015_nov12_123456_gmt, &s_timezone_gmt);

  // Further than 32 bits of milliseconds can say.
  pbl_cron_job_schedule_at(&job, s_2015_nov12_123456_gmt + 100 * PBL_SEC_PER_DAY);
  cl_assert(fake_work_get_next() != nullptr);
  const uint32_t timeout_ms = prv_wakeup_timeout_ms();
  cl_assert(timeout_ms > 20U * PBL_SEC_PER_DAY * 1000U);
  cl_assert(timeout_ms < 30U * PBL_SEC_PER_DAY * 1000U);

  // Waking up then runs nothing, and arms for the rest.
  fake_rtc_increment_time(24 * PBL_SEC_PER_DAY);
  pbl_cron_wakeup();
  cl_assert_equal_i((uintptr_t)job.cb_data, 0);
  cl_assert(fake_work_get_next() != nullptr);
  cl_assert(pbl_cron_job_unschedule(&job));
}
