/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/als/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_read_ret;
static int s_reads;
static int s_set_state_ret;
static int s_set_states;
static bool s_active;
static bool s_sampling;

static int prv_init(const struct pbl_als *als) {
  pbl_mutex_assert_held(&als->state->lock, true);
  return s_init_ret;
}

static int prv_read(const struct pbl_als *als, uint32_t *level) {
  pbl_mutex_assert_held(&als->state->lock, true);
  s_reads++;
  *level = 1234;
  return s_read_ret;
}

static int prv_set_state(const struct pbl_als *als, bool active, bool sampling) {
  pbl_mutex_assert_held(&als->state->lock, true);
  s_set_states++;
  s_active = active;
  s_sampling = sampling;
  return s_set_state_ret;
}

static const struct pbl_als_ops s_ops = {
  .init = prv_init,
  .read = prv_read,
  .set_state = prv_set_state,
};

static const struct pbl_als_ops s_no_state_ops = {
  .init = prv_init,
  .read = prv_read,
};

static const struct pbl_als_scale s_scale = {.offset = 100, .num = 3, .den = 2};
static const struct pbl_als_scale s_zero_scale = {.offset = 0, .num = 1, .den = 0};

PBL_ALS_STATE_DEFINE(s_als);
static const struct pbl_als s_als = PBL_ALS_INIT(s_als, "als", nullptr, &s_ops, &s_scale);

PBL_ALS_STATE_DEFINE(s_raw);
static const struct pbl_als s_raw = PBL_ALS_INIT(s_raw, "raw", nullptr, &s_no_state_ops, nullptr);

PBL_ALS_STATE_DEFINE(s_bad_scale);
static const struct pbl_als s_bad_scale =
    PBL_ALS_INIT(s_bad_scale, "bad", nullptr, &s_ops, &s_zero_scale);

PBL_TEST_SETUP(als) {
  s_als_device_state = (struct pbl_device_state){0};
  s_raw_device_state = (struct pbl_device_state){0};
  s_als_als_state.prime_count = 0;
  s_als_als_state.suspend_count = 0;
  s_raw_als_state.prime_count = 0;
  s_raw_als_state.suspend_count = 0;
  s_init_ret = 0;
  s_read_ret = 0;
  s_reads = 0;
  s_set_state_ret = 0;
  s_set_states = 0;
  s_active = false;
  s_sampling = false;
}

PBL_TEST_TEARDOWN(als) {
  fake_mutex_reset(true);
}

PBL_TEST(als, init) {
  pbl_test_assert(!pbl_als_is_ready(&s_als));
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);
  pbl_test_assert(pbl_als_is_ready(&s_als));
}

PBL_TEST(als, init_failure) {
  uint32_t level = 0;

  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), -EIO);
  pbl_test_assert(!pbl_als_is_ready(&s_als));
  pbl_test_assert_eq(pbl_als_read(&s_als, &level), -ENODEV);
}

PBL_TEST(als, read) {
  uint32_t level = 0;

  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);
  pbl_test_assert_eq(pbl_als_read(&s_als, &level), 0);
  pbl_test_assert_eq(level, 1234);

  s_read_ret = -EIO;
  pbl_test_assert_eq(pbl_als_read(&s_als, &level), -EIO);
}

PBL_TEST(als, not_ready_does_nothing) {
  uint32_t level = 0;

  pbl_test_assert_eq(pbl_als_read(&s_als, &level), -ENODEV);
  pbl_als_prime(&s_als);
  pbl_als_suspend(&s_als);
  pbl_als_resume(&s_als);
  pbl_als_release(&s_als);
  pbl_test_assert_eq(s_reads + s_set_states, 0);
  pbl_test_assert_eq(s_als_als_state.prime_count, 0);
  pbl_test_assert_eq(s_als_als_state.suspend_count, 0);
}

PBL_TEST(als, prime_release) {
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);

  pbl_als_prime(&s_als);
  pbl_test_assert(s_active);
  pbl_test_assert(s_sampling);
  pbl_als_prime(&s_als);
  pbl_test_assert_eq(s_set_states, 2);

  pbl_als_release(&s_als);
  pbl_test_assert(s_active);
  pbl_als_release(&s_als);
  pbl_test_assert(!s_active);
  pbl_test_assert(!s_sampling);
  pbl_test_assert_eq(s_set_states, 4);
}

PBL_TEST(als, suspend_stops_sampling) {
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);

  pbl_als_suspend(&s_als);
  pbl_test_assert(!s_active);
  pbl_test_assert(!s_sampling);

  pbl_als_prime(&s_als);
  pbl_test_assert(s_active);
  pbl_test_assert(!s_sampling);

  pbl_als_suspend(&s_als);
  pbl_als_resume(&s_als);
  pbl_test_assert(!s_sampling);
  pbl_als_resume(&s_als);
  pbl_test_assert(s_active);
  pbl_test_assert(s_sampling);

  pbl_als_release(&s_als);
}

PBL_TEST(als, set_state_error_keeps_counts) {
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);
  s_set_state_ret = -EIO;
  pbl_als_prime(&s_als);
  pbl_test_assert_eq(s_als_als_state.prime_count, 1);
  pbl_als_release(&s_als);
  pbl_test_assert_eq(s_als_als_state.prime_count, 0);
}

PBL_TEST(als, no_set_state_op) {
  pbl_test_assert_eq(pbl_device_init(&s_raw.dev), 0);
  pbl_als_prime(&s_raw);
  pbl_als_suspend(&s_raw);
  pbl_test_assert_eq(s_raw_als_state.prime_count, 1);
  pbl_test_assert_eq(s_raw_als_state.suspend_count, 1);
  pbl_als_resume(&s_raw);
  pbl_als_release(&s_raw);
  pbl_test_assert_eq(s_set_states, 0);
}

PBL_TEST(als, unbalanced_release_asserts) {
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);
  pbl_test_assert_panic(pbl_als_release(&s_als));
  pbl_mutex_unlock(&s_als_als_state.lock);
}

PBL_TEST(als, unbalanced_resume_asserts) {
  pbl_test_assert_eq(pbl_device_init(&s_als.dev), 0);
  pbl_test_assert_panic(pbl_als_resume(&s_als));
  pbl_mutex_unlock(&s_als_als_state.lock);
}

PBL_TEST(als, lux) {
  pbl_test_assert(pbl_als_has_lux(&s_als));
  pbl_test_assert_eq(pbl_als_to_lux(&s_als, 50), 0);
  pbl_test_assert_eq(pbl_als_to_lux(&s_als, 100), 0);
  pbl_test_assert_eq(pbl_als_to_lux(&s_als, 101), 1);
  pbl_test_assert_eq(pbl_als_to_lux(&s_als, 300), 300);
  pbl_test_assert_eq(pbl_als_to_lux(&s_als, UINT32_MAX), (uint32_t)((UINT32_MAX - 100ULL) * 3 / 2));
}

PBL_TEST(als, uncalibrated_keeps_counts) {
  pbl_test_assert(!pbl_als_has_lux(&s_raw));
  pbl_test_assert(!pbl_als_has_lux(&s_bad_scale));
  pbl_test_assert_eq(pbl_als_to_lux(&s_raw, 77), 77);
  pbl_test_assert_eq(pbl_als_to_lux(&s_bad_scale, 77), 77);
}
