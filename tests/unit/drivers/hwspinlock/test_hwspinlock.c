/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/hwspinlock/driver.h>

#include <pbl_test.h>

#define TIMEOUT_US 10U

static int s_irq_depth;
static int s_busy_tries;
static int s_trylock_ret;
static int s_trylocks;
static int s_unlocks;
static uint32_t s_waited_us;
static uint32_t s_id;

void pbl_irq_lock(void) {
  s_irq_depth++;
}

void pbl_irq_unlock(void) {
  pbl_test_assert(s_irq_depth > 0);
  s_irq_depth--;
}

void pbl_busy_wait_us(uint32_t us) {
  s_waited_us += us;
}

static int prv_trylock(const struct pbl_hwspinlock_controller *ctrl, uint32_t id) {
  pbl_test_assert(s_irq_depth > 0);
  s_trylocks++;
  s_id = id;
  if (s_busy_tries < 0 || s_trylocks <= s_busy_tries) {
    return -EBUSY;
  }
  return s_trylock_ret;
}

static void prv_unlock(const struct pbl_hwspinlock_controller *ctrl, uint32_t id) {
  pbl_test_assert(s_irq_depth > 0);
  pbl_test_assert_eq(id, s_id);
  s_unlocks++;
}

static const struct pbl_hwspinlock_controller_ops s_ops = {
  .trylock = prv_trylock,
  .unlock = prv_unlock,
};

PBL_HWSPINLOCK_CONTROLLER_STATE_DEFINE(s_ctrl);
static const struct pbl_hwspinlock_controller s_ctrl =
    PBL_HWSPINLOCK_CONTROLLER_INIT(s_ctrl, "hwsem", nullptr, nullptr, &s_ops, 4);

static const struct pbl_hwspinlock s_lock = {.ctrl = &s_ctrl, .id = 3};
static const struct pbl_hwspinlock s_bad = {.ctrl = &s_ctrl, .id = 4};
static const struct pbl_hwspinlock s_none = {.ctrl = nullptr};

PBL_TEST_SETUP(hwspinlock) {
  s_irq_depth = 0;
  s_busy_tries = 0;
  s_trylock_ret = 0;
  s_trylocks = 0;
  s_unlocks = 0;
  s_waited_us = 0;
  s_id = UINT32_MAX;
}

PBL_TEST(hwspinlock, lock_unlock) {
  pbl_test_assert_eq(pbl_hwspinlock_lock(&s_lock), 0);
  pbl_test_assert_eq(s_irq_depth, 1);
  pbl_test_assert_eq(s_id, 3);
  pbl_test_assert_eq(s_waited_us, 0);
  pbl_hwspinlock_unlock(&s_lock);
  pbl_test_assert_eq(s_unlocks, 1);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(hwspinlock, waits_while_busy) {
  s_busy_tries = 3;
  pbl_test_assert_eq(pbl_hwspinlock_lock(&s_lock), 0);
  pbl_test_assert_eq(s_trylocks, 4);
  pbl_test_assert_eq(s_waited_us, 3);
  pbl_hwspinlock_unlock(&s_lock);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(hwspinlock, times_out) {
  s_busy_tries = -1;
  pbl_test_assert_eq(pbl_hwspinlock_lock(&s_lock), -ETIMEDOUT);
  pbl_test_assert_eq(s_trylocks, TIMEOUT_US + 1);
  pbl_test_assert_eq(s_waited_us, TIMEOUT_US);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(hwspinlock, error_stops_waiting) {
  s_busy_tries = 2;
  s_trylock_ret = -EIO;
  pbl_test_assert_eq(pbl_hwspinlock_lock(&s_lock), -EIO);
  pbl_test_assert_eq(s_trylocks, 3);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(hwspinlock, invalid_id) {
  pbl_test_assert_eq(pbl_hwspinlock_lock(&s_bad), -EINVAL);
  pbl_test_assert_eq(s_trylocks, 0);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(hwspinlock, no_controller_only_masks_irqs) {
  pbl_test_assert_eq(pbl_hwspinlock_lock(&s_none), 0);
  pbl_test_assert_eq(s_irq_depth, 1);
  pbl_hwspinlock_unlock(&s_none);
  pbl_test_assert_eq(s_irq_depth, 0);
  pbl_test_assert_eq(s_trylocks + s_unlocks, 0);
}
