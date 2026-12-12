/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/watchdog/driver.h>

#include <pbl_test.h>

static int s_init_ret;
static int s_inits;
static int s_feeds;
static int s_feed_ret;
static bool s_running;
static int s_starts;
static int s_stops;
static pbl_watchdog_callback_t s_cb;
static void *s_cb_arg;

static int prv_init(const struct pbl_watchdog *wdt) {
  s_inits++;
  return s_init_ret;
}

static int prv_feed(const struct pbl_watchdog *wdt) {
  s_feeds++;
  return s_feed_ret;
}

static bool prv_is_running(const struct pbl_watchdog *wdt) {
  return s_running;
}

static int prv_start(const struct pbl_watchdog *wdt) {
  s_starts++;
  return 0;
}

static int prv_stop(const struct pbl_watchdog *wdt) {
  s_stops++;
  return -EPERM;
}

static int prv_set_callback(const struct pbl_watchdog *wdt, pbl_watchdog_callback_t cb, void *arg) {
  s_cb = cb;
  s_cb_arg = arg;
  return 0;
}

static const struct pbl_watchdog_ops s_full_ops = {
  .init = prv_init,
  .feed = prv_feed,
  .is_running = prv_is_running,
  .start = prv_start,
  .stop = prv_stop,
  .set_callback = prv_set_callback,
};

static const struct pbl_watchdog_ops s_min_ops = {
  .feed = prv_feed,
};

PBL_WATCHDOG_STATE_DEFINE(s_wdt);
static const struct pbl_watchdog s_wdt = PBL_WATCHDOG_INIT(s_wdt, "wdt", nullptr, &s_full_ops);

PBL_WATCHDOG_STATE_DEFINE(s_min);
static const struct pbl_watchdog s_min = PBL_WATCHDOG_INIT(s_min, "min", nullptr, &s_min_ops);

static void prv_cb(void *arg) {
}

PBL_TEST_SETUP(watchdog) {
  s_wdt_device_state = (struct pbl_device_state){0};
  s_min_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_inits = 0;
  s_feeds = 0;
  s_feed_ret = 0;
  s_running = false;
  s_starts = 0;
  s_stops = 0;
  s_cb = nullptr;
  s_cb_arg = nullptr;
}

PBL_TEST(watchdog, init_calls_driver) {
  pbl_test_assert_eq(pbl_device_init(&s_wdt.dev), 0);
  pbl_test_assert_eq(s_inits, 1);
  pbl_test_assert(pbl_device_is_ready(&s_wdt.dev));
}

PBL_TEST(watchdog, init_failure) {
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_wdt.dev), -EIO);
  pbl_test_assert_eq(pbl_watchdog_start(&s_wdt), -ENODEV);
  pbl_test_assert_eq(s_starts, 0);
}

PBL_TEST(watchdog, init_without_op) {
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert(pbl_device_is_ready(&s_min.dev));
}

PBL_TEST(watchdog, feed_ready) {
  pbl_test_assert_eq(pbl_device_init(&s_wdt.dev), 0);
  s_feed_ret = -EIO;
  pbl_test_assert_eq(pbl_watchdog_feed(&s_wdt), -EIO);
  pbl_test_assert_eq(s_feeds, 1);
}

PBL_TEST(watchdog, feed_before_init_when_running) {
  s_running = true;
  pbl_test_assert_eq(pbl_watchdog_feed(&s_wdt), 0);
  pbl_test_assert_eq(s_feeds, 1);
}

PBL_TEST(watchdog, feed_before_init_when_stopped) {
  pbl_test_assert_eq(pbl_watchdog_feed(&s_wdt), -ENODEV);
  pbl_test_assert_eq(pbl_watchdog_feed(&s_min), -ENODEV);
  pbl_test_assert_eq(s_feeds, 0);
}

PBL_TEST(watchdog, not_ready) {
  pbl_test_assert_eq(pbl_watchdog_start(&s_wdt), -ENODEV);
  pbl_test_assert_eq(pbl_watchdog_stop(&s_wdt), -ENODEV);
  pbl_test_assert_eq(pbl_watchdog_set_callback(&s_wdt, prv_cb, nullptr), -ENODEV);
  pbl_test_assert_eq(s_starts + s_stops, 0);
  pbl_test_assert_ptr_eq(s_cb, nullptr);
}

PBL_TEST(watchdog, ops_reach_driver) {
  int arg;

  pbl_test_assert_eq(pbl_device_init(&s_wdt.dev), 0);
  pbl_test_assert_eq(pbl_watchdog_start(&s_wdt), 0);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(pbl_watchdog_stop(&s_wdt), -EPERM);
  pbl_test_assert_eq(s_stops, 1);
  pbl_test_assert_eq(pbl_watchdog_set_callback(&s_wdt, prv_cb, &arg), 0);
  pbl_test_assert_ptr_eq(s_cb, prv_cb);
  pbl_test_assert_ptr_eq(s_cb_arg, &arg);
}

PBL_TEST(watchdog, optional_ops_unsupported) {
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert_eq(pbl_watchdog_start(&s_min), -ENOTSUP);
  pbl_test_assert_eq(pbl_watchdog_stop(&s_min), -ENOTSUP);
  pbl_test_assert_eq(pbl_watchdog_set_callback(&s_min, prv_cb, nullptr), -ENOTSUP);
  pbl_test_assert_eq(pbl_watchdog_feed(&s_min), 0);
}
