/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/dac/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_inits;
static int s_write_ret;
static uint32_t s_channel;
static int32_t s_microvolt;

static int prv_init(const struct pbl_dac *dac) {
  pbl_mutex_assert_held(&dac->state->lock, true);
  s_inits++;
  return s_init_ret;
}

static int prv_write(const struct pbl_dac *dac, uint32_t channel, int32_t microvolt) {
  pbl_mutex_assert_held(&dac->state->lock, true);
  s_channel = channel;
  s_microvolt = microvolt;
  return s_write_ret;
}

static const struct pbl_dac_ops s_ops = {
  .init = prv_init,
  .write = prv_write,
};

static const struct pbl_dac_ops s_no_init_ops = {
  .write = prv_write,
};

PBL_DAC_STATE_DEFINE(s_dac);
static const struct pbl_dac s_dac = PBL_DAC_INIT(s_dac, "dac", nullptr, &s_ops, 2);

PBL_DAC_STATE_DEFINE(s_plain);
static const struct pbl_dac s_plain = PBL_DAC_INIT(s_plain, "plain", nullptr, &s_no_init_ops, 1);

static const struct pbl_dac_channel s_ch1 = PBL_DAC_CHANNEL(&s_dac, 1);
static const struct pbl_dac_channel s_ch2 = PBL_DAC_CHANNEL(&s_dac, 2);
static const struct pbl_dac_channel s_plain_ch0 = PBL_DAC_CHANNEL(&s_plain, 0);

PBL_TEST_SETUP(dac) {
  s_dac_device_state = (struct pbl_device_state){0};
  s_plain_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_inits = 0;
  s_write_ret = 0;
  s_channel = UINT32_MAX;
  s_microvolt = -1;
}

PBL_TEST_TEARDOWN(dac) {
  fake_mutex_reset(true);
}

PBL_TEST(dac, init_locked) {
  pbl_test_assert_eq(pbl_device_init(&s_dac.dev), 0);
  pbl_test_assert_eq(s_inits, 1);
}

PBL_TEST(dac, init_failure) {
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_dac.dev), -EIO);
  pbl_test_assert_eq(pbl_dac_write(&s_ch1, 1000000), -ENODEV);
  pbl_test_assert_eq(s_channel, UINT32_MAX);
}

PBL_TEST(dac, init_without_op) {
  pbl_test_assert_eq(pbl_device_init(&s_plain.dev), 0);
  pbl_test_assert_eq(pbl_dac_write(&s_plain_ch0, 1000000), 0);
  pbl_test_assert_eq(s_channel, 0);
}

PBL_TEST(dac, write) {
  pbl_test_assert_eq(pbl_device_init(&s_dac.dev), 0);
  pbl_test_assert_eq(pbl_dac_write(&s_ch1, 1500000), 0);
  pbl_test_assert_eq(s_channel, 1);
  pbl_test_assert_eq(s_microvolt, 1500000);
}

PBL_TEST(dac, write_error) {
  pbl_test_assert_eq(pbl_device_init(&s_dac.dev), 0);
  s_write_ret = -ERANGE;
  pbl_test_assert_eq(pbl_dac_write(&s_ch1, 5000000), -ERANGE);
}

PBL_TEST(dac, invalid_channel) {
  pbl_test_assert_eq(pbl_device_init(&s_dac.dev), 0);
  pbl_test_assert_eq(pbl_dac_write(&s_ch2, 1000000), -EINVAL);
  pbl_test_assert_eq(s_channel, UINT32_MAX);
}

PBL_TEST(dac, not_ready) {
  pbl_test_assert_eq(pbl_dac_write(&s_ch1, 1000000), -ENODEV);
  pbl_test_assert_eq(s_channel, UINT32_MAX);
}
