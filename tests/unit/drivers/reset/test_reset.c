/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/reset/driver.h>

#include <pbl_test.h>

static int s_lock_depth;
static char s_log[16];
static int s_assert_ret;

void pbl_irq_lock(void) {
  s_lock_depth++;
}

void pbl_irq_unlock(void) {
  s_lock_depth--;
}

static void prv_log(char c) {
  size_t n = strlen(s_log);

  s_log[n] = c;
  s_log[n + 1] = '\0';
}

static int prv_assert(const struct pbl_reset_controller *ctrl, uint32_t id) {
  pbl_test_assert(s_lock_depth > 0);
  pbl_test_assert_eq(id, 2);
  prv_log('a');
  return s_assert_ret;
}

static int prv_deassert(const struct pbl_reset_controller *ctrl, uint32_t id) {
  pbl_test_assert(s_lock_depth > 0);
  pbl_test_assert_eq(id, 2);
  prv_log('d');
  return 0;
}

static const struct pbl_reset_controller_ops s_ops = {
  .assert = prv_assert,
  .deassert = prv_deassert,
};

PBL_RESET_CONTROLLER_STATE_DEFINE(s_ctrl);
static const struct pbl_reset_controller s_ctrl =
    PBL_RESET_CONTROLLER_INIT(s_ctrl, "rst", nullptr, nullptr, &s_ops, 4);

static const struct pbl_reset s_rst = PBL_RESET(&s_ctrl, 2);
static const struct pbl_reset s_rst_bad = PBL_RESET(&s_ctrl, 4);
static const struct pbl_reset s_rst_none = PBL_RESET_NONE;

PBL_TEST_SETUP(reset) {
  s_lock_depth = 0;
  s_log[0] = '\0';
  s_assert_ret = 0;
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
}

PBL_TEST(reset, assert_deassert) {
  pbl_test_assert_eq(pbl_reset_assert(&s_rst), 0);
  pbl_test_assert_eq(pbl_reset_deassert(&s_rst), 0);
  pbl_test_assert_str_eq(s_log, "ad");
  pbl_test_assert_eq(s_lock_depth, 0);
}

PBL_TEST(reset, pulse) {
  pbl_test_assert_eq(pbl_reset_reset(&s_rst), 0);
  pbl_test_assert_str_eq(s_log, "ad");
}

PBL_TEST(reset, pulse_stops_on_failure) {
  s_assert_ret = -EIO;
  pbl_test_assert_eq(pbl_reset_reset(&s_rst), -EIO);
  pbl_test_assert_str_eq(s_log, "a");
}

PBL_TEST(reset, invalid_id) {
  pbl_test_assert_eq(pbl_reset_assert(&s_rst_bad), -EINVAL);
  pbl_test_assert_eq(pbl_reset_deassert(&s_rst_bad), -EINVAL);
  pbl_test_assert_str_eq(s_log, "");
}

PBL_TEST(reset, none_does_nothing) {
  pbl_test_assert(!pbl_reset_is_connected(&s_rst_none));
  pbl_test_assert(pbl_reset_is_connected(&s_rst));
  pbl_test_assert_eq(pbl_reset_init(&s_rst_none), 0);
  pbl_test_assert_eq(pbl_reset_assert(&s_rst_none), 0);
  pbl_test_assert_eq(pbl_reset_deassert(&s_rst_none), 0);
  pbl_test_assert_eq(pbl_reset_reset(&s_rst_none), 0);
  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_lock_depth, 0);
}
