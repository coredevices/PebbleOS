/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/pinctrl/driver.h>

#include <pbl_test.h>

#define REG 0x40001000U

static int s_calls;
static uint32_t s_pin;
static uintptr_t s_reg;
static int s_configure_ret;

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  pbl_test_assert_eq(num_pins, 1);
  s_calls++;
  s_pin = pins[0];
  s_reg = reg;
  return s_configure_ret;
}

static const struct pbl_pinctrl_controller_ops s_ops = {
  .configure = prv_configure,
};

PBL_DEVICE_STATE_DEFINE(s_ctrl);
static const struct pbl_pinctrl_controller s_ctrl =
    PBL_PINCTRL_CONTROLLER_INIT(s_ctrl, "pinctrl", nullptr, &s_ops, 8, nullptr);

PBL_PINCTRL_STATE_DEFINE(s_default, &s_ctrl, 5U);

static const struct pbl_pinctrl s_pinctrl = PBL_PINCTRL(&s_default, nullptr, REG);
static const struct pbl_pinctrl s_pinctrl_none = PBL_PINCTRL(nullptr, nullptr, REG);

PBL_TEST_SETUP(pinctrl) {
  s_calls = 0;
  s_pin = 0U;
  s_reg = 0U;
  s_configure_ret = 0;
}

PBL_TEST(pinctrl, select) {
  pbl_test_assert(pbl_pinctrl_has_state(&s_pinctrl, PBL_PINCTRL_STATE_DEFAULT));
  pbl_test_assert_eq(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_DEFAULT), 0);
  pbl_test_assert_eq(s_calls, 1);
  pbl_test_assert_eq(s_pin, 5U);
  pbl_test_assert_eq(s_reg, REG);
}

PBL_TEST(pinctrl, select_failure) {
  s_configure_ret = -EIO;
  pbl_test_assert_eq(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_DEFAULT), -EIO);
}

PBL_TEST(pinctrl, absent_state_does_nothing) {
  pbl_test_assert(!pbl_pinctrl_has_state(&s_pinctrl, PBL_PINCTRL_STATE_SLEEP));
  pbl_test_assert(!pbl_pinctrl_has_state(&s_pinctrl_none, PBL_PINCTRL_STATE_DEFAULT));
  pbl_test_assert_eq(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_SLEEP), 0);
  pbl_test_assert_eq(pbl_pinctrl_select_state(&s_pinctrl_none, PBL_PINCTRL_STATE_DEFAULT), 0);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(pinctrl, invalid_state) {
  pbl_test_assert(!pbl_pinctrl_has_state(&s_pinctrl, PBL_PINCTRL_STATE_COUNT));
  pbl_test_assert_eq(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_COUNT), -EINVAL);
  pbl_test_assert_eq(s_calls, 0);
}
