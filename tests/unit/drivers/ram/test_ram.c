/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/ram/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static unsigned int s_on;
static unsigned int s_off;
static unsigned int s_retain;
static unsigned int s_resume;
static unsigned int s_quiesce;
static int s_on_ret;
static int s_off_ret;
static int s_retain_ret;
static int s_resume_ret;
static int s_quiesce_ret;

static int prv_init(const struct pbl_ram *ram) {
  ram->state->base = 0x60000000U;
  ram->state->size = 0x100000U;
  return 0;
}

static int prv_power_on(const struct pbl_ram *ram) {
  if (s_on_ret == 0) {
    s_on++;
  }
  return s_on_ret;
}

static int prv_power_off(const struct pbl_ram *ram) {
  if (s_off_ret == 0) {
    s_off++;
  }
  return s_off_ret;
}

static int prv_retain(const struct pbl_ram *ram) {
  if (s_retain_ret == 0) {
    s_retain++;
  }
  return s_retain_ret;
}

static int prv_resume(const struct pbl_ram *ram) {
  s_resume++;
  return s_resume_ret;
}

static int prv_quiesce(const struct pbl_ram *ram) {
  s_quiesce++;
  return s_quiesce_ret;
}

static const struct pbl_ram_ops s_ops = {
  .init = prv_init,
  .power_on = prv_power_on,
  .power_off = prv_power_off,
  .retain = prv_retain,
  .resume = prv_resume,
  .quiesce = prv_quiesce,
};

PBL_RAM_STATE_DEFINE(s_ram);
static const struct pbl_ram s_ram = PBL_RAM_INIT(s_ram, "ram", nullptr, &s_ops);

static void prv_deep_sleep(void) {
  pbl_test_assert_eq(pbl_ram_suspend(&s_ram), 0);
  pbl_test_assert_eq(pbl_ram_resume(&s_ram), 0);
}

PBL_TEST_SETUP(ram) {
  s_on = s_off = s_retain = s_resume = s_quiesce = 0U;
  s_on_ret = s_off_ret = s_retain_ret = s_resume_ret = s_quiesce_ret = 0;
  s_ram_ram_state.users = 0U;
  s_ram_ram_state.on = false;
  s_ram_ram_state.retained = false;
  pbl_test_assert_eq(pbl_device_init(&s_ram.dev), 0);
}

PBL_TEST_TEARDOWN(ram) {
  fake_mutex_assert_all_unlocked();
}

PBL_TEST(ram, region_from_the_driver) {
  uintptr_t base;
  size_t size;

  pbl_ram_get_region(&s_ram, &base, &size);
  pbl_test_assert_eq(base, 0x60000000U);
  pbl_test_assert_eq(size, 0x100000U);
}

PBL_TEST(ram, first_user_powers_on) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_test_assert_eq(s_on, 1);

  pbl_ram_put(&s_ram);
  pbl_ram_put(&s_ram);
  // Still on until deep sleep
  pbl_test_assert_eq(s_off, 0);
}

PBL_TEST(ram, off_in_deep_sleep_without_users) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_ram_put(&s_ram);

  prv_deep_sleep();
  pbl_test_assert_eq(s_off, 1);
  pbl_test_assert_eq(s_retain, 0);
  pbl_test_assert_eq(s_resume, 0);

  // Already off
  prv_deep_sleep();
  pbl_test_assert_eq(s_off, 1);

  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_test_assert_eq(s_on, 2);
  pbl_ram_put(&s_ram);
}

PBL_TEST(ram, reused_before_deep_sleep_stays_on) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_ram_put(&s_ram);
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_test_assert_eq(s_on, 1);
  pbl_test_assert_eq(s_off, 0);
  pbl_ram_put(&s_ram);
}

PBL_TEST(ram, retained_in_deep_sleep_with_users) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);

  prv_deep_sleep();
  pbl_test_assert_eq(s_retain, 1);
  pbl_test_assert_eq(s_resume, 1);
  pbl_test_assert_eq(s_off, 0);

  pbl_ram_put(&s_ram);
}

PBL_TEST(ram, power_on_failure) {
  s_on_ret = -EIO;
  pbl_test_assert_eq(pbl_ram_get(&s_ram), -EIO);
  pbl_test_assert_eq(s_ram_ram_state.users, 0);

  s_on_ret = 0;
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_ram_put(&s_ram);
}

PBL_TEST(ram, power_off_failure_leaves_it_on) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_ram_put(&s_ram);

  s_off_ret = -EIO;
  pbl_test_assert_eq(pbl_ram_suspend(&s_ram), -EIO);

  s_off_ret = 0;
  prv_deep_sleep();
  pbl_test_assert_eq(s_off, 1);
}

PBL_TEST(ram, retain_failure_leaves_it_on) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);

  s_retain_ret = -EIO;
  pbl_test_assert_eq(pbl_ram_suspend(&s_ram), -EIO);
  pbl_test_assert_eq(pbl_ram_resume(&s_ram), 0);
  pbl_test_assert_eq(s_resume, 0);

  s_retain_ret = 0;
  prv_deep_sleep();
  pbl_test_assert_eq(s_retain, 1);
  pbl_test_assert_eq(s_resume, 1);

  pbl_ram_put(&s_ram);
}

PBL_TEST(ram, resume_failure) {
  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);

  s_resume_ret = -EIO;
  pbl_test_assert_eq(pbl_ram_suspend(&s_ram), 0);
  pbl_test_assert_eq(pbl_ram_resume(&s_ram), -EIO);

  pbl_ram_put(&s_ram);
}

PBL_TEST(ram, quiesced_only_while_on) {
  pbl_test_assert_eq(pbl_ram_quiesce(&s_ram), 0);
  pbl_test_assert_eq(s_quiesce, 0);

  pbl_test_assert_eq(pbl_ram_get(&s_ram), 0);
  pbl_test_assert_eq(pbl_ram_quiesce(&s_ram), 0);
  pbl_test_assert_eq(s_quiesce, 1);

  s_quiesce_ret = -EIO;
  pbl_test_assert_eq(pbl_ram_quiesce(&s_ram), -EIO);
  pbl_ram_put(&s_ram);
}
