/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/adc/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_init_ret;
static int s_inits;
static int s_read_ret;
static uint32_t s_channel;

static int prv_init(const struct pbl_adc *adc) {
  pbl_mutex_assert_held(&adc->state->lock, true);
  s_inits++;
  return s_init_ret;
}

static int prv_read(const struct pbl_adc *adc, uint32_t channel, int32_t *microvolt) {
  pbl_mutex_assert_held(&adc->state->lock, true);
  s_channel = channel;
  *microvolt = 1800000;
  return s_read_ret;
}

static const struct pbl_adc_ops s_ops = {
  .init = prv_init,
  .read = prv_read,
};

static const struct pbl_adc_ops s_no_init_ops = {
  .read = prv_read,
};

PBL_ADC_STATE_DEFINE(s_adc);
static const struct pbl_adc s_adc = PBL_ADC_INIT(s_adc, "adc", nullptr, &s_ops, 2);

PBL_ADC_STATE_DEFINE(s_plain);
static const struct pbl_adc s_plain = PBL_ADC_INIT(s_plain, "plain", nullptr, &s_no_init_ops, 1);

static const struct pbl_adc_channel s_ch1 = PBL_ADC_CHANNEL(&s_adc, 1);
static const struct pbl_adc_channel s_ch2 = PBL_ADC_CHANNEL(&s_adc, 2);
static const struct pbl_adc_channel s_plain_ch0 = PBL_ADC_CHANNEL(&s_plain, 0);

PBL_TEST_SETUP(adc) {
  s_adc_device_state = (struct pbl_device_state){0};
  s_plain_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_inits = 0;
  s_read_ret = 0;
  s_channel = UINT32_MAX;
}

PBL_TEST_TEARDOWN(adc) {
  fake_mutex_reset(true);
}

PBL_TEST(adc, init_locked) {
  pbl_test_assert_eq(pbl_device_init(&s_adc.dev), 0);
  pbl_test_assert_eq(s_inits, 1);
}

PBL_TEST(adc, init_failure) {
  int32_t uv = 0;

  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_adc.dev), -EIO);
  pbl_test_assert_eq(pbl_adc_read(&s_ch1, &uv), -ENODEV);
  pbl_test_assert_eq(s_channel, UINT32_MAX);
}

PBL_TEST(adc, init_without_op) {
  int32_t uv = 0;

  pbl_test_assert_eq(pbl_device_init(&s_plain.dev), 0);
  pbl_test_assert_eq(pbl_adc_read(&s_plain_ch0, &uv), 0);
  pbl_test_assert_eq(s_channel, 0);
}

PBL_TEST(adc, read) {
  int32_t uv = 0;

  pbl_test_assert_eq(pbl_device_init(&s_adc.dev), 0);
  pbl_test_assert_eq(pbl_adc_read(&s_ch1, &uv), 0);
  pbl_test_assert_eq(uv, 1800000);
  pbl_test_assert_eq(s_channel, 1);
}

PBL_TEST(adc, read_error) {
  int32_t uv = 0;

  pbl_test_assert_eq(pbl_device_init(&s_adc.dev), 0);
  s_read_ret = -ETIMEDOUT;
  pbl_test_assert_eq(pbl_adc_read(&s_ch1, &uv), -ETIMEDOUT);
}

PBL_TEST(adc, invalid_channel) {
  int32_t uv = 0;

  pbl_test_assert_eq(pbl_device_init(&s_adc.dev), 0);
  pbl_test_assert_eq(pbl_adc_read(&s_ch2, &uv), -EINVAL);
  pbl_test_assert_eq(s_channel, UINT32_MAX);
}

PBL_TEST(adc, not_ready) {
  int32_t uv = 0;

  pbl_test_assert_eq(pbl_adc_read(&s_ch1, &uv), -ENODEV);
  pbl_test_assert_eq(s_channel, UINT32_MAX);
}
