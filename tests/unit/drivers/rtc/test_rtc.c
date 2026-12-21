/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/rtc/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static time_t s_time;
static int s_ret;
static time_t s_alarm;
static pbl_rtc_alarm_callback_t s_cb;
static void *s_cb_arg;
static int s_cancels;

static int prv_init(const struct pbl_device *dev) {
  return s_init_ret;
}

static int prv_get_time(const struct pbl_rtc *rtc, time_t *t) {
  pbl_mutex_assert_held(&rtc->state->lock, true);
  *t = s_time;
  return s_ret;
}

static int prv_set_time(const struct pbl_rtc *rtc, time_t t) {
  pbl_mutex_assert_held(&rtc->state->lock, true);
  s_time = t;
  return s_ret;
}

static void prv_get_range(const struct pbl_rtc *rtc, time_t *min, time_t *max) {
  *min = 946684800;
  *max = 4102444799;
}

static int prv_set_alarm(const struct pbl_rtc *rtc, time_t t, pbl_rtc_alarm_callback_t cb,
                         void *user_data) {
  pbl_mutex_assert_held(&rtc->state->lock, true);
  s_alarm = t;
  s_cb = cb;
  s_cb_arg = user_data;
  return 0;
}

static int prv_cancel_alarm(const struct pbl_rtc *rtc) {
  pbl_mutex_assert_held(&rtc->state->lock, true);
  s_cancels++;
  return 0;
}

static const struct pbl_rtc_ops s_full_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
  .set_alarm = prv_set_alarm,
  .cancel_alarm = prv_cancel_alarm,
};

static const struct pbl_rtc_ops s_min_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
};

PBL_RTC_STATE_DEFINE(s_rtc);
static const struct pbl_rtc s_rtc = PBL_RTC_INIT(s_rtc, "rtc", prv_init, nullptr, &s_full_ops);

PBL_RTC_STATE_DEFINE(s_min);
static const struct pbl_rtc s_min = PBL_RTC_INIT(s_min, "min", nullptr, nullptr, &s_min_ops);

static void prv_cb(const struct pbl_rtc *rtc, void *user_data) {
}

PBL_TEST_SETUP(rtc) {
  s_rtc_device_state = (struct pbl_device_state){0};
  s_min_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_time = 0;
  s_ret = 0;
  s_alarm = 0;
  s_cb = nullptr;
  s_cb_arg = nullptr;
  s_cancels = 0;
}

PBL_TEST_TEARDOWN(rtc) {
  fake_mutex_reset(true);
}

PBL_TEST(rtc, init) {
  pbl_test_assert_eq(pbl_rtc_init(&s_rtc), 0);
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_rtc_init(&s_rtc), 0);
}

PBL_TEST(rtc, init_failure) {
  time_t t;

  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_rtc_init(&s_rtc), -EIO);
  pbl_test_assert_eq(pbl_rtc_get_time(&s_rtc, &t), -ENODEV);
}

PBL_TEST(rtc, not_ready) {
  time_t t = 7;

  pbl_test_assert_eq(pbl_rtc_get_time(&s_rtc, &t), -ENODEV);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, 1234), -ENODEV);
  pbl_test_assert_eq(pbl_rtc_set_alarm(&s_rtc, 1, prv_cb, nullptr), -ENODEV);
  pbl_test_assert_eq(pbl_rtc_cancel_alarm(&s_rtc), -ENODEV);
  pbl_test_assert_eq(t, 7);
  pbl_test_assert_eq(s_time, 0);
  pbl_test_assert_ptr_eq(s_cb, nullptr);
  pbl_test_assert_eq(s_cancels, 0);
}

PBL_TEST(rtc, time) {
  time_t t = 0;

  pbl_test_assert_eq(pbl_rtc_init(&s_rtc), 0);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, 1700000000), 0);
  pbl_test_assert_eq(pbl_rtc_get_time(&s_rtc, &t), 0);
  pbl_test_assert_eq(t, 1700000000);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_rtc_get_time(&s_rtc, &t), -EIO);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, 1700000001), -EIO);
}

PBL_TEST(rtc, time_out_of_range) {
  pbl_test_assert_eq(pbl_rtc_init(&s_rtc), 0);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, 946684799), -EINVAL);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, 4102444800), -EINVAL);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, -1), -EINVAL);
  // Not passed to the driver
  pbl_test_assert_eq(s_time, 0);
  pbl_test_assert_eq(pbl_rtc_set_time(&s_rtc, 4102444799), 0);
  pbl_test_assert_eq(s_time, 4102444799);
}

PBL_TEST(rtc, range_without_init) {
  time_t min = 0;
  time_t max = 0;

  // Not ready, and nothing written
  pbl_rtc_get_range(&s_rtc, &min, &max);
  pbl_test_assert_eq(min, 946684800);
  pbl_test_assert_eq(max, 4102444799);
  pbl_test_assert_eq(s_time, 0);
}

PBL_TEST(rtc, alarm) {
  int arg;

  pbl_test_assert_eq(pbl_rtc_init(&s_rtc), 0);
  pbl_test_assert_eq(pbl_rtc_set_alarm(&s_rtc, 42, prv_cb, &arg), 0);
  pbl_test_assert_eq(s_alarm, 42);
  pbl_test_assert_ptr_eq(s_cb, prv_cb);
  pbl_test_assert_ptr_eq(s_cb_arg, &arg);
  pbl_test_assert_eq(pbl_rtc_cancel_alarm(&s_rtc), 0);
  pbl_test_assert_eq(s_cancels, 1);
}

PBL_TEST(rtc, alarm_unsupported) {
  pbl_test_assert_eq(pbl_rtc_init(&s_min), 0);
  pbl_test_assert_eq(pbl_rtc_set_alarm(&s_min, 42, prv_cb, nullptr), -ENOTSUP);
  pbl_test_assert_eq(pbl_rtc_cancel_alarm(&s_min), -ENOTSUP);
}
