/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/regulator/driver.h>

#include <clar.h>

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

void test_regulator__initialize(void) {
  cl_assert_equal_i(pbl_device_init(&s_reg.dev), 0);
  s_enables = 0;
  s_disables = 0;
}

void test_regulator__use_count(void) {
  cl_assert(!pbl_regulator_is_enabled(&s_reg));
  cl_assert_equal_i(pbl_regulator_enable(&s_reg), 0);
  cl_assert_equal_i(pbl_regulator_enable(&s_reg), 0);
  cl_assert_equal_i(s_enables, 1);
  cl_assert(pbl_regulator_is_enabled(&s_reg));
  cl_assert_equal_i(pbl_regulator_power_cycle(&s_reg, 0U), -EBUSY);
  cl_assert_equal_i(pbl_regulator_disable(&s_reg), 0);
  cl_assert_equal_i(s_disables, 0);
  cl_assert_equal_i(pbl_regulator_disable(&s_reg), 0);
  cl_assert_equal_i(s_disables, 1);
  cl_assert(!pbl_regulator_is_enabled(&s_reg));
}

void test_regulator__none_does_nothing(void) {
  cl_assert_equal_i(pbl_regulator_enable(nullptr), 0);
  cl_assert(pbl_regulator_is_enabled(nullptr));
  cl_assert_equal_i(pbl_regulator_disable(nullptr), 0);
  cl_assert_equal_i(pbl_regulator_power_cycle(nullptr, 0U), -ENOTSUP);
  cl_assert_equal_i(s_enables, 0);
  cl_assert_equal_i(s_disables, 0);
}
