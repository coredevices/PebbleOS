/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/regulator/driver.h>

#include <pbl_test.h>

static int s_enables;
static int s_disables;

static int prv_enable(const struct pbl_regulator *reg) {
  s_enables++;
  return 0;
}

static int prv_disable(const struct pbl_regulator *reg) {
  s_disables++;
  return 0;
}

static const struct pbl_regulator_ops s_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
};

PBL_REGULATOR_STATE_DEFINE(s_reg);
static const struct pbl_regulator s_reg =
    PBL_REGULATOR_INIT(s_reg, "reg", nullptr, &s_ops, 0U, false);

static int s_child_ret;

static int prv_child_enable(const struct pbl_regulator *reg) {
  pbl_test_assert(pbl_regulator_is_enabled(&s_reg));
  return s_child_ret;
}

static int prv_child_disable(const struct pbl_regulator *reg) {
  return 0;
}

static const struct pbl_regulator_ops s_child_ops = {
  .enable = prv_child_enable,
  .disable = prv_child_disable,
};

PBL_REGULATOR_STATE_DEFINE(s_child);
static const struct pbl_regulator s_child =
    PBL_REGULATOR_INIT(s_child, "child", nullptr, &s_child_ops, 0U, false, &s_reg);

PBL_TEST_SETUP(regulator) {
  pbl_test_assert_eq(pbl_device_init(&s_reg.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_child.dev), 0);
  s_child_ret = 0;
  s_enables = 0;
  s_disables = 0;
}

PBL_TEST(regulator, use_count) {
  pbl_test_assert(!pbl_regulator_is_enabled(&s_reg));
  pbl_test_assert_eq(pbl_regulator_enable(&s_reg), 0);
  pbl_test_assert_eq(pbl_regulator_enable(&s_reg), 0);
  pbl_test_assert_eq(s_enables, 1);
  pbl_test_assert(pbl_regulator_is_enabled(&s_reg));
  pbl_test_assert_eq(pbl_regulator_power_cycle(&s_reg, 0U), -EBUSY);
  pbl_test_assert_eq(pbl_regulator_disable(&s_reg), 0);
  pbl_test_assert_eq(s_disables, 0);
  pbl_test_assert_eq(pbl_regulator_disable(&s_reg), 0);
  pbl_test_assert_eq(s_disables, 1);
  pbl_test_assert(!pbl_regulator_is_enabled(&s_reg));
}

PBL_TEST(regulator, none_does_nothing) {
  pbl_test_assert_eq(pbl_regulator_enable(nullptr), 0);
  pbl_test_assert(pbl_regulator_is_enabled(nullptr));
  pbl_test_assert_eq(pbl_regulator_disable(nullptr), 0);
  pbl_test_assert_eq(pbl_regulator_power_cycle(nullptr, 0U), -ENOTSUP);
  pbl_test_assert_eq(s_enables, 0);
  pbl_test_assert_eq(s_disables, 0);
}

PBL_TEST(regulator, supply_on_while_supplied) {
  pbl_test_assert_eq(pbl_regulator_enable(&s_child), 0);
  pbl_test_assert_eq(pbl_regulator_enable(&s_child), 0);
  pbl_test_assert_eq(s_enables, 1);
  pbl_test_assert_eq(pbl_regulator_disable(&s_child), 0);
  pbl_test_assert(pbl_regulator_is_enabled(&s_reg));
  pbl_test_assert_eq(pbl_regulator_disable(&s_child), 0);
  pbl_test_assert(!pbl_regulator_is_enabled(&s_reg));
  pbl_test_assert_eq(s_disables, 1);
}

PBL_TEST(regulator, supply_released_on_failure) {
  s_child_ret = -EIO;
  pbl_test_assert_eq(pbl_regulator_enable(&s_child), -EIO);
  pbl_test_assert(!pbl_regulator_is_enabled(&s_child));
  pbl_test_assert(!pbl_regulator_is_enabled(&s_reg));
}
