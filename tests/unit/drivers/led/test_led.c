/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/led/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_sets;
static int s_refreshes;
static uint8_t s_brightness;
static uint32_t s_color;
static int s_ret;

static int prv_set(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color) {
  pbl_mutex_assert_held(&led->state->lock, true);
  s_sets++;
  s_brightness = brightness;
  s_color = rgb_color;
  return s_ret;
}

static int prv_refresh(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color) {
  pbl_mutex_assert_held(&led->state->lock, true);
  s_refreshes++;
  s_brightness = brightness;
  s_color = rgb_color;
  return s_ret;
}

static const struct pbl_led_ops s_ops = {
  .set = prv_set,
  .refresh = prv_refresh,
};

static const struct pbl_led_ops s_set_only_ops = {
  .set = prv_set,
};

PBL_LED_STATE_DEFINE(s_led);
static const struct pbl_led s_led = PBL_LED_INIT(s_led, "led", nullptr, nullptr, &s_ops);

PBL_LED_STATE_DEFINE(s_simple);
static const struct pbl_led s_simple =
    PBL_LED_INIT(s_simple, "simple", nullptr, nullptr, &s_set_only_ops);

PBL_TEST_SETUP(led) {
  s_led_device_state = (struct pbl_device_state){0};
  s_simple_device_state = (struct pbl_device_state){0};
  s_sets = 0;
  s_refreshes = 0;
  s_brightness = 0;
  s_color = 0;
  s_ret = 0;
}

PBL_TEST_TEARDOWN(led) {
  fake_mutex_reset(true);
}

PBL_TEST(led, set) {
  pbl_test_assert_eq(pbl_device_init(&s_led.dev), 0);
  pbl_test_assert_eq(pbl_led_set(&s_led, 50, 0x00ff00), 0);
  pbl_test_assert_eq(s_sets, 1);
  pbl_test_assert_eq(s_brightness, 50);
  pbl_test_assert_eq(s_color, 0x00ff00);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_led_set(&s_led, 50, 0x00ff00), -EIO);
}

PBL_TEST(led, refresh) {
  pbl_test_assert_eq(pbl_device_init(&s_led.dev), 0);
  pbl_test_assert_eq(pbl_led_refresh(&s_led, 10, 0xff0000), 0);
  pbl_test_assert_eq(s_refreshes, 1);
  pbl_test_assert_eq(s_sets, 0);
  pbl_test_assert_eq(s_color, 0xff0000);
}

PBL_TEST(led, refresh_falls_back_to_set) {
  pbl_test_assert_eq(pbl_device_init(&s_simple.dev), 0);
  s_ret = -EIO;
  pbl_test_assert_eq(pbl_led_refresh(&s_simple, 20, 0x0000ff), -EIO);
  pbl_test_assert_eq(s_sets, 1);
  pbl_test_assert_eq(s_brightness, 20);
  pbl_test_assert_eq(s_color, 0x0000ff);
}

PBL_TEST(led, not_ready) {
  pbl_test_assert_eq(pbl_led_set(&s_led, 1, 1), -ENODEV);
  pbl_test_assert_eq(pbl_led_refresh(&s_led, 1, 1), -ENODEV);
  pbl_test_assert_eq(s_sets + s_refreshes, 0);
}
