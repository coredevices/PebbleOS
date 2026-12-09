/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/haptics/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_ret;
static int s_calls;
static int8_t s_strength;
static uint8_t s_cali_in;
static uint8_t s_cali;

static int prv_init(const struct pbl_haptics *vibe) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  return s_init_ret;
}

static int prv_start(const struct pbl_haptics *vibe, int8_t strength) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_strength = strength;
  return s_ret;
}

static int prv_stop(const struct pbl_haptics *vibe) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_strength = 0;
  return s_ret;
}

static int prv_calibrate(const struct pbl_haptics *vibe, uint8_t *cali) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_cali_in = *cali;
  if (s_ret == 0) {
    *cali = 0x42;
  }
  return s_ret;
}

static int prv_set_calibration(const struct pbl_haptics *vibe, uint8_t cali) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_cali = cali;
  return s_ret;
}

static const struct pbl_haptics_ops s_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .calibrate = prv_calibrate,
  .set_calibration = prv_set_calibration,
};

static const struct pbl_haptics_ops s_min_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
};

PBL_HAPTICS_STATE_DEFINE(s_haptics);
static const struct pbl_haptics s_haptics =
    PBL_HAPTICS_INIT(s_haptics, "haptics", nullptr, &s_ops, -30);

PBL_HAPTICS_STATE_DEFINE(s_min);
static const struct pbl_haptics s_min = PBL_HAPTICS_INIT(s_min, "min", nullptr, &s_min_ops, 0);

PBL_TEST_SETUP(haptics) {
  s_haptics_device_state = (struct pbl_device_state){0};
  s_min_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_ret = 0;
  s_calls = 0;
  s_strength = 0;
  s_cali_in = 0;
  s_cali = 0;
}

PBL_TEST_TEARDOWN(haptics) {
  fake_mutex_reset(true);
}

PBL_TEST(haptics, init_failure) {
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), -EIO);
  pbl_test_assert_eq(pbl_haptics_start(&s_haptics, 50), -ENODEV);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(haptics, start_stop) {
  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_haptics_start(&s_haptics, -80), 0);
  pbl_test_assert_eq(s_strength, -80);
  pbl_test_assert_eq(pbl_haptics_stop(&s_haptics), 0);
  pbl_test_assert_eq(s_strength, 0);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_haptics_start(&s_haptics, 10), -EIO);
  pbl_test_assert_eq(pbl_haptics_stop(&s_haptics), -EIO);
}

PBL_TEST(haptics, braking_strength) {
  pbl_test_assert_eq(pbl_haptics_get_braking_strength(&s_haptics), -30);
  pbl_test_assert_eq(pbl_haptics_get_braking_strength(&s_min), 0);
}

PBL_TEST(haptics, calibrate) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_haptics, &cali), 0);
  pbl_test_assert_eq(s_cali_in, PBL_HAPTICS_CALIBRATION_NONE);
  pbl_test_assert_eq(cali, 0x42);

  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_haptics, 0x42), 0);
  pbl_test_assert_eq(s_cali, 0x42);
}

PBL_TEST(haptics, calibrate_failure_reports_none) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  s_ret = -EIO;
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_haptics, &cali), -EIO);
  pbl_test_assert_eq(cali, PBL_HAPTICS_CALIBRATION_NONE);
  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_haptics, 1), -EIO);
}

PBL_TEST(haptics, calibration_unsupported) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_min, &cali), -ENOTSUP);
  pbl_test_assert_eq(cali, 7);
  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_min, 1), -ENOTSUP);
}

PBL_TEST(haptics, not_ready) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_haptics_start(&s_haptics, 1), -ENODEV);
  pbl_test_assert_eq(pbl_haptics_stop(&s_haptics), -ENODEV);
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_haptics, &cali), -ENODEV);
  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_haptics, 1), -ENODEV);
  pbl_test_assert_eq(cali, 7);
  pbl_test_assert_eq(s_calls, 0);
}
