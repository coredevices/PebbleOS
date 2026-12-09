/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/haptics/driver.h>
#include <pbl/util/bits.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_ret;
static int s_calls;
static uint8_t s_amplitude;
static enum pbl_haptics_primitive s_primitive;
static uint8_t s_scale;
static struct pbl_haptics_primitive_cfg s_cfgs[PBL_HAPTICS_PRIMITIVE_COUNT];
static unsigned int s_cfgs_set;
static uint8_t s_cali[PBL_HAPTICS_CALIBRATION_SIZE_MAX];
static size_t s_cali_len;

static int prv_init(const struct pbl_haptics *haptics) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  return s_init_ret;
}

static int prv_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  s_calls++;
  s_amplitude = amplitude;
  return s_ret;
}

static int prv_off(const struct pbl_haptics *haptics) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  s_calls++;
  s_amplitude = 0;
  return s_ret;
}

static int prv_play(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
                    uint8_t scale, uint32_t *duration_ms) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  s_calls++;
  s_primitive = primitive;
  s_scale = scale;
  *duration_ms = 35;
  return s_ret;
}

static int prv_set_primitive(const struct pbl_haptics *haptics,
                             enum pbl_haptics_primitive primitive,
                             const struct pbl_haptics_primitive_cfg *cfg) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  s_cfgs[primitive] = *cfg;
  s_cfgs_set |= PBL_BIT(primitive);
  return s_ret;
}

static int prv_calibrate(const struct pbl_haptics *haptics, uint8_t *data, size_t *len) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  s_calls++;
  if (s_ret != 0) {
    return s_ret;
  }
  data[0] = 0x10;
  data[1] = 0x5a;
  data[2] = 0x03;
  *len = 3;
  return 0;
}

static int prv_set_calibration(const struct pbl_haptics *haptics, const uint8_t *data, size_t len) {
  pbl_mutex_assert_held(&haptics->state->lock, true);
  s_calls++;
  memcpy(s_cali, data, len);
  s_cali_len = len;
  return s_ret;
}

static const struct pbl_haptics_ops s_ops = {
  .init = prv_init,
  .on = prv_on,
  .off = prv_off,
  .play = prv_play,
  .set_primitive = prv_set_primitive,
  .calibrate = prv_calibrate,
  .set_calibration = prv_set_calibration,
};

static const struct pbl_haptics_ops s_min_ops = {
  .init = prv_init,
  .on = prv_on,
  .off = prv_off,
};

// Takes an amplitude, has a tick and a thud but no click, and may be overdriven to 150
PBL_HAPTICS_STATE_DEFINE(s_haptics);
static const struct pbl_haptics s_haptics = PBL_HAPTICS_INIT(
    s_haptics, "haptics", nullptr, &s_ops, .actuator = PBL_HAPTICS_ACTUATOR_LRA,
    .caps = PBL_HAPTICS_CAP_AMPLITUDE | PBL_HAPTICS_CAP_CALIBRATE,
    .primitives = PBL_BIT(PBL_HAPTICS_PRIMITIVE_TICK) | PBL_BIT(PBL_HAPTICS_PRIMITIVE_THUD),
    .amplitude_max = 150);

// Only vibrates or not
PBL_HAPTICS_STATE_DEFINE(s_min);
static const struct pbl_haptics s_min = PBL_HAPTICS_INIT(s_min, "min", nullptr, &s_min_ops);

PBL_TEST_SETUP(haptics) {
  s_haptics_device_state = (struct pbl_device_state){0};
  s_min_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_ret = 0;
  s_calls = 0;
  s_amplitude = 0;
  s_primitive = PBL_HAPTICS_PRIMITIVE_COUNT;
  s_scale = 0;
  memset(s_cfgs, 0, sizeof(s_cfgs));
  s_cfgs_set = 0;
  memset(s_cali, 0, sizeof(s_cali));
  s_cali_len = 0;
}

PBL_TEST_TEARDOWN(haptics) {
  fake_mutex_reset(true);
}

PBL_TEST(haptics, init_failure) {
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), -EIO);
  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 50), -ENODEV);
  pbl_test_assert_eq(s_calls, 0);
  pbl_test_assert_eq(s_cfgs_set, 0);
}

PBL_TEST(haptics, init_sets_configured_primitives) {
  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  // Only the primitives the actuator has
  pbl_test_assert_eq(s_cfgs_set,
                     PBL_BIT(PBL_HAPTICS_PRIMITIVE_TICK) | PBL_BIT(PBL_HAPTICS_PRIMITIVE_THUD));
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_TICK].duration_us, CONFIG_HAPTICS_TICK_US);
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_TICK].amplitude, CONFIG_HAPTICS_TICK_AMPLITUDE);
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_THUD].duration_us, CONFIG_HAPTICS_THUD_US);
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_THUD].amplitude, CONFIG_HAPTICS_THUD_AMPLITUDE);
}

PBL_TEST(haptics, on_off) {
  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 80), 0);
  pbl_test_assert_eq(s_amplitude, 80);
  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 30), 0);
  pbl_test_assert_eq(s_amplitude, 30);
  pbl_test_assert_eq(pbl_haptics_off(&s_haptics), 0);
  pbl_test_assert_eq(s_amplitude, 0);

  // An amplitude of 0 turns the actuator off
  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 80), 0);
  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 0), 0);
  pbl_test_assert_eq(s_amplitude, 0);

  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, PBL_HAPTICS_AMPLITUDE_MAX + 1), -EINVAL);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 10), -EIO);
  pbl_test_assert_eq(pbl_haptics_off(&s_haptics), -EIO);
}

PBL_TEST(haptics, on_without_amplitude_is_full) {
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  pbl_test_assert_eq(pbl_haptics_on(&s_min, 10), 0);
  pbl_test_assert_eq(s_amplitude, PBL_HAPTICS_AMPLITUDE_MAX);
}

PBL_TEST(haptics, play) {
  uint32_t duration_ms = 0;

  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_THUD, 60, &duration_ms), 0);
  pbl_test_assert_eq(s_primitive, PBL_HAPTICS_PRIMITIVE_THUD);
  pbl_test_assert_eq(s_scale, 60);
  pbl_test_assert_eq(duration_ms, 35);

  // The duration is optional
  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, 100, nullptr), 0);

  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, 0, nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK,
                                      PBL_HAPTICS_AMPLITUDE_MAX + 1, nullptr),
                     -EINVAL);

  s_ret = -EIO;
  duration_ms = 7;
  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, 100, &duration_ms),
                     -EIO);
  pbl_test_assert_eq(duration_ms, 7);
}

PBL_TEST(haptics, play_primitive_the_actuator_lacks) {
  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  s_calls = 0;

  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_CLICK, 100, nullptr),
                     -ENOTSUP);
  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_COUNT, 100, nullptr),
                     -ENOTSUP);
  pbl_test_assert_eq(pbl_haptics_play(&s_min, PBL_HAPTICS_PRIMITIVE_TICK, 100, nullptr), -ENOTSUP);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(haptics, set_primitive) {
  const struct pbl_haptics_primitive_cfg cfg = {.duration_us = 20000, .amplitude = 150};
  struct pbl_haptics_primitive_cfg bad = cfg;

  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_haptics_set_primitive(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, &cfg), 0);
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_TICK].duration_us, 20000);
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_TICK].amplitude, 150);

  // Up to what the actuator may be overdriven to
  bad.amplitude = 151;
  pbl_test_assert_eq(pbl_haptics_set_primitive(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, &bad),
                     -ERANGE);
  bad.amplitude = 0;
  pbl_test_assert_eq(pbl_haptics_set_primitive(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, &bad),
                     -ERANGE);
  pbl_test_assert_eq(s_cfgs[PBL_HAPTICS_PRIMITIVE_TICK].amplitude, 150);

  pbl_test_assert_eq(pbl_haptics_set_primitive(&s_haptics, PBL_HAPTICS_PRIMITIVE_CLICK, &cfg),
                     -ENOTSUP);

  s_ret = -ERANGE;
  pbl_test_assert_eq(pbl_haptics_set_primitive(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, &cfg),
                     -ERANGE);
}

PBL_TEST(haptics, calibrate) {
  uint8_t data[PBL_HAPTICS_CALIBRATION_SIZE_MAX] = {0};
  size_t len = 0;

  pbl_test_assert_eq(pbl_device_init(&s_haptics.dev), 0);
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_haptics, data, &len), 0);
  pbl_test_assert_eq(len, 3);
  pbl_test_assert_eq(data[0], 0x10);
  pbl_test_assert_eq(data[1], 0x5a);
  pbl_test_assert_eq(data[2], 0x03);

  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_haptics, data, len), 0);
  pbl_test_assert_eq(s_cali_len, 3);
  pbl_test_assert_eq(s_cali[1], 0x5a);

  s_ret = -EIO;
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_haptics, data, &len), -EIO);
  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_haptics, data, len), -EIO);
}

PBL_TEST(haptics, calibration_unsupported) {
  uint8_t data[PBL_HAPTICS_CALIBRATION_SIZE_MAX] = {0};
  size_t len = 7;

  pbl_test_assert_eq(pbl_device_init(&s_min.dev), 0);
  s_calls = 0;
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_min, data, &len), -ENOTSUP);
  pbl_test_assert_eq(len, 7);
  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_min, data, 1), -ENOTSUP);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(haptics, not_ready) {
  const struct pbl_haptics_primitive_cfg cfg = {.duration_us = 20000, .amplitude = 100};
  uint8_t data[PBL_HAPTICS_CALIBRATION_SIZE_MAX] = {0};
  size_t len = 7;

  pbl_test_assert_eq(pbl_haptics_on(&s_haptics, 1), -ENODEV);
  pbl_test_assert_eq(pbl_haptics_off(&s_haptics), -ENODEV);
  pbl_test_assert_eq(pbl_haptics_play(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, 100, nullptr),
                     -ENODEV);
  pbl_test_assert_eq(pbl_haptics_set_primitive(&s_haptics, PBL_HAPTICS_PRIMITIVE_TICK, &cfg),
                     -ENODEV);
  pbl_test_assert_eq(pbl_haptics_calibrate(&s_haptics, data, &len), -ENODEV);
  pbl_test_assert_eq(pbl_haptics_set_calibration(&s_haptics, data, 1), -ENODEV);
  pbl_test_assert_eq(len, 7);
  pbl_test_assert_eq(s_calls, 0);
  pbl_test_assert_eq(s_cfgs_set, 0);
}
