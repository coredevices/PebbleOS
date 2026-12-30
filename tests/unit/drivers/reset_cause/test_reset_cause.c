/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/reset_cause/driver.h>

#include <pbl_test.h>

static pbl_reset_cause_t s_hw;
static int s_read_ret;
static int s_reads;
static int s_clear_ret;

static int prv_read(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes) {
  s_reads++;
  *causes = s_hw;
  return s_read_ret;
}

static int prv_clear(const struct pbl_reset_cause *rc) {
  s_hw = 0;
  return s_clear_ret;
}

static const struct pbl_reset_cause_ops s_ops = {
  .read = prv_read,
  .clear = prv_clear,
};

PBL_RESET_CAUSE_STATE_DEFINE(s_rc);
static const struct pbl_reset_cause s_rc = PBL_RESET_CAUSE_INIT(s_rc, "rc", nullptr, &s_ops);

PBL_TEST_SETUP(reset_cause) {
  s_rc_device_state = (struct pbl_device_state){0};
  s_rc_reset_causes = 0;
  s_hw = PBL_RESET_CAUSE_WATCHDOG | PBL_RESET_CAUSE_PIN;
  s_read_ret = 0;
  s_reads = 0;
  s_clear_ret = 0;
}

PBL_TEST(reset_cause, latched_at_init) {
  pbl_reset_cause_t causes = 0;

  pbl_test_assert_eq(pbl_device_init(&s_rc.dev), 0);
  pbl_test_assert_eq(s_reads, 1);

  pbl_test_assert_eq(pbl_reset_cause_clear(&s_rc), 0);
  pbl_test_assert_eq(pbl_reset_cause_get(&s_rc, &causes), 0);
  pbl_test_assert_eq(causes, PBL_RESET_CAUSE_WATCHDOG | PBL_RESET_CAUSE_PIN);
  pbl_test_assert_eq(s_reads, 1);
}

PBL_TEST(reset_cause, clear_error) {
  pbl_test_assert_eq(pbl_device_init(&s_rc.dev), 0);
  s_clear_ret = -EIO;
  pbl_test_assert_eq(pbl_reset_cause_clear(&s_rc), -EIO);
}

PBL_TEST(reset_cause, read_failure) {
  pbl_reset_cause_t causes = 0;

  s_read_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_rc.dev), -EIO);
  pbl_test_assert_eq(pbl_reset_cause_get(&s_rc, &causes), -ENODEV);
  pbl_test_assert_eq(pbl_reset_cause_clear(&s_rc), -ENODEV);
  pbl_test_assert_eq(causes, 0);
}

PBL_TEST(reset_cause, not_ready) {
  pbl_reset_cause_t causes = 0;

  pbl_test_assert_eq(pbl_reset_cause_get(&s_rc, &causes), -ENODEV);
  pbl_test_assert_eq(pbl_reset_cause_clear(&s_rc), -ENODEV);
  pbl_test_assert_eq(s_hw, PBL_RESET_CAUSE_WATCHDOG | PBL_RESET_CAUSE_PIN);
}
