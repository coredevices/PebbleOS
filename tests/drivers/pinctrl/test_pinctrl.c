/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/pinctrl/driver.h>

#include <clar.h>

#define REG 0x40001000U

static int s_calls;
static uint32_t s_pin;
static uintptr_t s_reg;
static int s_configure_ret;

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  cl_assert_equal_i(num_pins, 1);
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

void test_pinctrl__initialize(void) {
  s_calls = 0;
  s_pin = 0U;
  s_reg = 0U;
  s_configure_ret = 0;
}

void test_pinctrl__select(void) {
  cl_assert(pbl_pinctrl_has_state(&s_pinctrl, PBL_PINCTRL_STATE_DEFAULT));
  cl_assert_equal_i(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_DEFAULT), 0);
  cl_assert_equal_i(s_calls, 1);
  cl_assert_equal_i(s_pin, 5U);
  cl_assert_equal_i(s_reg, REG);
}

void test_pinctrl__select_failure(void) {
  s_configure_ret = -EIO;
  cl_assert_equal_i(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_DEFAULT), -EIO);
}

void test_pinctrl__absent_state_does_nothing(void) {
  cl_assert(!pbl_pinctrl_has_state(&s_pinctrl, PBL_PINCTRL_STATE_SLEEP));
  cl_assert(!pbl_pinctrl_has_state(&s_pinctrl_none, PBL_PINCTRL_STATE_DEFAULT));
  cl_assert_equal_i(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_SLEEP), 0);
  cl_assert_equal_i(pbl_pinctrl_select_state(&s_pinctrl_none, PBL_PINCTRL_STATE_DEFAULT), 0);
  cl_assert_equal_i(s_calls, 0);
}

void test_pinctrl__invalid_state(void) {
  cl_assert(!pbl_pinctrl_has_state(&s_pinctrl, PBL_PINCTRL_STATE_COUNT));
  cl_assert_equal_i(pbl_pinctrl_select_state(&s_pinctrl, PBL_PINCTRL_STATE_COUNT), -EINVAL);
  cl_assert_equal_i(s_calls, 0);
}
