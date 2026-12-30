/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/input/driver.h>

#include <pbl_test.h>

static int s_init_ret;
static int s_inhibit_ret;
static int s_uninhibit_ret;
static int s_inhibit_count;
static int s_uninhibit_count;

static int prv_init(const struct pbl_device *dev) {
  return s_init_ret;
}

static int prv_inhibit(const struct pbl_input *input) {
  s_inhibit_count++;
  return s_inhibit_ret;
}

static int prv_uninhibit(const struct pbl_input *input) {
  s_uninhibit_count++;
  return s_uninhibit_ret;
}

static const struct pbl_input_ops s_ops = {
  .inhibit = prv_inhibit,
  .uninhibit = prv_uninhibit,
};

PBL_INPUT_STATE_DEFINE(s_dev);
static const struct pbl_input s_dev = PBL_INPUT_INIT(s_dev, "dev", prv_init, nullptr, &s_ops);

PBL_INPUT_STATE_DEFINE(s_keys);
static const struct pbl_input s_keys = PBL_INPUT_INIT(s_keys, "keys", prv_init, nullptr, nullptr);

PBL_INPUT_STATE_DEFINE(s_absent);
static const struct pbl_input s_absent =
    PBL_INPUT_INIT(s_absent, "absent", prv_init, nullptr, &s_ops);

PBL_TEST_SETUP(input_class) {
  s_init_ret = 0;
  s_inhibit_ret = 0;
  s_uninhibit_ret = 0;
  pbl_test_assert_eq(pbl_device_init(&s_dev.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_keys.dev), 0);
  pbl_test_assert_eq(pbl_input_uninhibit(&s_dev), 0);
  s_inhibit_count = 0;
  s_uninhibit_count = 0;
}

PBL_TEST(input_class, inhibit_and_uninhibit) {
  pbl_test_assert(!pbl_input_is_inhibited(&s_dev));

  pbl_test_assert_eq(pbl_input_inhibit(&s_dev), 0);
  pbl_test_assert_eq(pbl_input_inhibit(&s_dev), 0);
  pbl_test_assert_eq(s_inhibit_count, 1);
  pbl_test_assert(pbl_input_is_inhibited(&s_dev));

  pbl_test_assert_eq(pbl_input_uninhibit(&s_dev), 0);
  pbl_test_assert_eq(pbl_input_uninhibit(&s_dev), 0);
  pbl_test_assert_eq(s_uninhibit_count, 1);
  pbl_test_assert(!pbl_input_is_inhibited(&s_dev));
}

PBL_TEST(input_class, failed_inhibit_leaves_it_uninhibited) {
  s_inhibit_ret = -EIO;
  pbl_test_assert_eq(pbl_input_inhibit(&s_dev), -EIO);
  pbl_test_assert(!pbl_input_is_inhibited(&s_dev));
}

PBL_TEST(input_class, failed_uninhibit_leaves_it_inhibited) {
  pbl_test_assert_eq(pbl_input_inhibit(&s_dev), 0);

  s_uninhibit_ret = -EIO;
  pbl_test_assert_eq(pbl_input_uninhibit(&s_dev), -EIO);
  pbl_test_assert(pbl_input_is_inhibited(&s_dev));

  s_uninhibit_ret = 0;
  pbl_test_assert_eq(pbl_input_uninhibit(&s_dev), 0);
  pbl_test_assert(!pbl_input_is_inhibited(&s_dev));
}

PBL_TEST(input_class, no_ops) {
  pbl_test_assert_eq(pbl_input_inhibit(&s_keys), -ENOTSUP);
  pbl_test_assert_eq(pbl_input_uninhibit(&s_keys), -ENOTSUP);
  pbl_test_assert(!pbl_input_is_inhibited(&s_keys));
}

PBL_TEST(input_class, not_ready) {
  s_init_ret = -ENODEV;
  pbl_test_assert_eq(pbl_device_init(&s_absent.dev), -ENODEV);
  pbl_test_assert_eq(pbl_input_inhibit(&s_absent), -ENODEV);
  pbl_test_assert_eq(pbl_input_uninhibit(&s_absent), -ENODEV);
  pbl_test_assert_eq(s_inhibit_count, 0);
}
