/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/vibe/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_ret;
static int s_calls;
static int8_t s_strength;
static uint8_t s_cali_in;
static uint8_t s_cali;

static int prv_init(const struct pbl_vibe *vibe) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  return s_init_ret;
}

static int prv_start(const struct pbl_vibe *vibe, int8_t strength) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_strength = strength;
  return s_ret;
}

static int prv_stop(const struct pbl_vibe *vibe) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_strength = 0;
  return s_ret;
}

static int prv_calibrate(const struct pbl_vibe *vibe, uint8_t *cali) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_cali_in = *cali;
  if (s_ret == 0) {
    *cali = 0x42;
  }
  return s_ret;
}

static int prv_set_calibration(const struct pbl_vibe *vibe, uint8_t cali) {
  pbl_mutex_assert_held(&vibe->state->lock, true);
  s_calls++;
  s_cali = cali;
  return s_ret;
}

static const struct pbl_vibe_ops s_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .calibrate = prv_calibrate,
  .set_calibration = prv_set_calibration,
};

static const struct pbl_vibe_ops s_min_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
};

PBL_VIBE_STATE_DEFINE(s_vibe);
static const struct pbl_vibe s_vibe = PBL_VIBE_INIT(s_vibe, "vibe", nullptr, &s_ops, -30);

PBL_VIBE_STATE_DEFINE(s_min);
static const struct pbl_vibe s_min = PBL_VIBE_INIT(s_min, "min", nullptr, &s_min_ops, 0);

PBL_TEST_SETUP(vibe) {
  s_vibe_device_state = (struct pbl_device_state){0};
  s_min_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_ret = 0;
  s_calls = 0;
  s_strength = 0;
  s_cali_in = 0;
  s_cali = 0;
}

PBL_TEST_TEARDOWN(vibe) {
  fake_mutex_reset(true);
}

PBL_TEST(vibe, init_failure) {
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_vibe.dev), -EIO);
  pbl_test_assert_eq(pbl_vibe_start(&s_vibe, 50), -ENODEV);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(vibe, start_stop) {
  pbl_test_assert_eq(pbl_device_init(&s_vibe.dev), 0);
  pbl_test_assert_eq(pbl_vibe_start(&s_vibe, -80), 0);
  pbl_test_assert_eq(s_strength, -80);
  pbl_test_assert_eq(pbl_vibe_stop(&s_vibe), 0);
  pbl_test_assert_eq(s_strength, 0);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_vibe_start(&s_vibe, 10), -EIO);
  pbl_test_assert_eq(pbl_vibe_stop(&s_vibe), -EIO);
}

PBL_TEST(vibe, braking_strength) {
  pbl_test_assert_eq(pbl_vibe_get_braking_strength(&s_vibe), -30);
  pbl_test_assert_eq(pbl_vibe_get_braking_strength(&s_min), 0);
}

PBL_TEST(vibe, calibrate) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_device_init(&s_vibe.dev), 0);
  pbl_test_assert_eq(pbl_vibe_calibrate(&s_vibe, &cali), 0);
  pbl_test_assert_eq(s_cali_in, PBL_VIBE_CALIBRATION_NONE);
  pbl_test_assert_eq(cali, 0x42);

  pbl_test_assert_eq(pbl_vibe_set_calibration(&s_vibe, 0x42), 0);
  pbl_test_assert_eq(s_cali, 0x42);
}

PBL_TEST(vibe, calibrate_failure_reports_none) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_device_init(&s_vibe.dev), 0);
  s_ret = -EIO;
  pbl_test_assert_eq(pbl_vibe_calibrate(&s_vibe, &cali), -EIO);
  pbl_test_assert_eq(cali, PBL_VIBE_CALIBRATION_NONE);
  pbl_test_assert_eq(pbl_vibe_set_calibration(&s_vibe, 1), -EIO);
}

PBL_TEST(vibe, calibration_unsupported) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert_eq(pbl_vibe_calibrate(&s_min, &cali), -ENOTSUP);
  pbl_test_assert_eq(cali, 7);
  pbl_test_assert_eq(pbl_vibe_set_calibration(&s_min, 1), -ENOTSUP);
}

PBL_TEST(vibe, not_ready) {
  uint8_t cali = 7;

  pbl_test_assert_eq(pbl_vibe_start(&s_vibe, 1), -ENODEV);
  pbl_test_assert_eq(pbl_vibe_stop(&s_vibe), -ENODEV);
  pbl_test_assert_eq(pbl_vibe_calibrate(&s_vibe, &cali), -ENODEV);
  pbl_test_assert_eq(pbl_vibe_set_calibration(&s_vibe, 1), -ENODEV);
  pbl_test_assert_eq(cali, 7);
  pbl_test_assert_eq(s_calls, 0);
}
