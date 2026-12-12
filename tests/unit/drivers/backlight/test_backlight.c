/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/backlight/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_inits;
static int s_ret;
static int s_sets;
static uint8_t s_brightness;
static int s_refreshes;
static uint32_t s_color;

static int prv_init(const struct pbl_backlight *bl) {
  pbl_mutex_assert_held(&bl->state->lock, true);
  s_inits++;
  return s_init_ret;
}

static int prv_set_brightness(const struct pbl_backlight *bl, uint8_t brightness) {
  pbl_mutex_assert_held(&bl->state->lock, true);
  s_sets++;
  s_brightness = brightness;
  return s_ret;
}

static uint8_t prv_get_level(const struct pbl_backlight *bl, uint8_t brightness) {
  return brightness / 2U;
}

static int prv_refresh(const struct pbl_backlight *bl) {
  pbl_mutex_assert_held(&bl->state->lock, true);
  s_refreshes++;
  return s_ret;
}

static int prv_set_color(const struct pbl_backlight *bl, uint32_t rgb_color) {
  pbl_mutex_assert_held(&bl->state->lock, true);
  s_color = rgb_color;
  return s_ret;
}

static const struct pbl_backlight_ops s_ops = {
  .init = prv_init,
  .set_brightness = prv_set_brightness,
  .get_level = prv_get_level,
  .refresh = prv_refresh,
  .set_color = prv_set_color,
};

static const struct pbl_backlight_ops s_min_ops = {
  .set_brightness = prv_set_brightness,
};

PBL_BACKLIGHT_STATE_DEFINE(s_bl);
static const struct pbl_backlight s_bl = PBL_BACKLIGHT_INIT(s_bl, "bl", nullptr, &s_ops);

PBL_BACKLIGHT_STATE_DEFINE(s_min);
static const struct pbl_backlight s_min = PBL_BACKLIGHT_INIT(s_min, "min", nullptr, &s_min_ops);

PBL_TEST_SETUP(backlight) {
  s_bl_device_state = (struct pbl_device_state){0};
  s_min_device_state = (struct pbl_device_state){0};
  s_bl_backlight_state.brightness = 0;
  s_bl_backlight_state.color = BACKLIGHT_COLOR_WARM_WHITE;
  s_min_backlight_state.brightness = 0;
  s_init_ret = 0;
  s_inits = 0;
  s_ret = 0;
  s_sets = 0;
  s_brightness = 0;
  s_refreshes = 0;
  s_color = 0;
}

PBL_TEST_TEARDOWN(backlight) {
  fake_mutex_reset(true);
}

PBL_TEST(backlight, init) {
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), 0);
  pbl_test_assert_eq(s_inits, 1);
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
}

PBL_TEST(backlight, init_failure) {
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), -EIO);
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 10), -ENODEV);
  pbl_test_assert_eq(s_sets, 0);
}

PBL_TEST(backlight, set_brightness) {
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), 0);
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 40), 0);
  pbl_test_assert_eq(s_brightness, 40);
  pbl_test_assert_eq(s_bl_backlight_state.brightness, 40);
}

PBL_TEST(backlight, set_brightness_clamps) {
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), 0);
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 255), 0);
  pbl_test_assert_eq(s_brightness, PBL_BACKLIGHT_BRIGHTNESS_MAX);
  pbl_test_assert_eq(s_bl_backlight_state.brightness, PBL_BACKLIGHT_BRIGHTNESS_MAX);
}

PBL_TEST(backlight, set_brightness_error_keeps_state) {
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), 0);
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 40), 0);
  s_ret = -EIO;
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 80), -EIO);
  pbl_test_assert_eq(s_bl_backlight_state.brightness, 40);
}

PBL_TEST(backlight, get_level) {
  pbl_test_assert_eq(pbl_backlight_get_level(&s_bl, 60), 30);
  pbl_test_assert_eq(pbl_backlight_get_level(&s_bl, 200), PBL_BACKLIGHT_BRIGHTNESS_MAX / 2U);
  pbl_test_assert_eq(pbl_backlight_get_level(&s_min, 60), 60);
  pbl_test_assert_eq(pbl_backlight_get_level(&s_min, 200), PBL_BACKLIGHT_BRIGHTNESS_MAX);
}

PBL_TEST(backlight, refresh_only_when_lit) {
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), 0);
  pbl_test_assert_eq(pbl_backlight_refresh(&s_bl), 0);
  pbl_test_assert_eq(s_refreshes, 0);

  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 1), 0);
  s_ret = -EIO;
  pbl_test_assert_eq(pbl_backlight_refresh(&s_bl), -EIO);
  pbl_test_assert_eq(s_refreshes, 1);
}

PBL_TEST(backlight, refresh_without_op) {
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_min, 50), 0);
  pbl_test_assert_eq(pbl_backlight_refresh(&s_min), 0);
}

PBL_TEST(backlight, color) {
  pbl_test_assert_eq(pbl_backlight_get_color(&s_bl), BACKLIGHT_COLOR_WARM_WHITE);
  pbl_test_assert_eq(pbl_device_init(&s_bl.dev), 0);
  pbl_test_assert_eq(pbl_backlight_set_color(&s_bl, 0x123456), 0);
  pbl_test_assert_eq(s_color, 0x123456);
  pbl_test_assert_eq(pbl_backlight_get_color(&s_bl), 0x123456);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_backlight_set_color(&s_bl, 0xabcdef), -EIO);
  pbl_test_assert_eq(pbl_backlight_get_color(&s_bl), 0x123456);
}

PBL_TEST(backlight, color_unsupported) {
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert_eq(pbl_backlight_set_color(&s_min, 0x123456), -ENOTSUP);
  pbl_test_assert_eq(pbl_backlight_get_color(&s_min), BACKLIGHT_COLOR_WARM_WHITE);
}

PBL_TEST(backlight, not_ready) {
  pbl_test_assert_eq(pbl_backlight_set_brightness(&s_bl, 10), -ENODEV);
  pbl_test_assert_eq(pbl_backlight_refresh(&s_bl), -ENODEV);
  pbl_test_assert_eq(pbl_backlight_set_color(&s_bl, 1), -ENODEV);
  pbl_test_assert_eq(s_sets + s_refreshes, 0);
  pbl_test_assert_eq(s_color, 0);
}
