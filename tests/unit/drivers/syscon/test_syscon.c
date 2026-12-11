/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/syscon/driver.h>

#include <pbl_test.h>

static int s_irq_depth;
static uint32_t s_regs[4];
static int s_read_ret;
static int s_write_ret;
static int s_writes;
static bool s_check_locked;

void pbl_irq_lock(void) {
  s_irq_depth++;
}

void pbl_irq_unlock(void) {
  pbl_test_assert(s_irq_depth > 0);
  s_irq_depth--;
}

static int prv_read(const struct pbl_syscon *syscon, uint32_t offset, uint32_t *val) {
  if (s_check_locked) {
    pbl_test_assert(s_irq_depth > 0);
  }
  if (s_read_ret != 0) {
    return s_read_ret;
  }
  *val = s_regs[offset / 4U];
  return 0;
}

static int prv_write(const struct pbl_syscon *syscon, uint32_t offset, uint32_t val) {
  if (s_check_locked) {
    pbl_test_assert(s_irq_depth > 0);
  }
  s_writes++;
  if (s_write_ret != 0) {
    return s_write_ret;
  }
  s_regs[offset / 4U] = val;
  return 0;
}

static const struct pbl_syscon_ops s_ops = {
  .read = prv_read,
  .write = prv_write,
};

PBL_SYSCON_STATE_DEFINE(s_syscon);
static const struct pbl_syscon s_syscon = PBL_SYSCON_INIT(s_syscon, "syscon", nullptr, &s_ops);

PBL_TEST_SETUP(syscon) {
  s_syscon_device_state = (struct pbl_device_state){0};
  s_irq_depth = 0;
  for (size_t i = 0; i < 4; i++) {
    s_regs[i] = 0;
  }
  s_read_ret = 0;
  s_write_ret = 0;
  s_writes = 0;
  s_check_locked = false;
}

PBL_TEST(syscon, read_write) {
  uint32_t val = 0;

  pbl_test_assert_eq(pbl_device_init(&s_syscon.dev), 0);
  pbl_test_assert_eq(pbl_syscon_write(&s_syscon, 8, 0xdeadbeef), 0);
  pbl_test_assert_eq(s_regs[2], 0xdeadbeef);
  pbl_test_assert_eq(pbl_syscon_read(&s_syscon, 8, &val), 0);
  pbl_test_assert_eq(val, 0xdeadbeef);

  s_read_ret = -EIO;
  s_write_ret = -EACCES;
  pbl_test_assert_eq(pbl_syscon_read(&s_syscon, 8, &val), -EIO);
  pbl_test_assert_eq(pbl_syscon_write(&s_syscon, 8, 1), -EACCES);
}

PBL_TEST(syscon, update_bits) {
  pbl_test_assert_eq(pbl_device_init(&s_syscon.dev), 0);
  s_regs[1] = 0xff00ff00;
  s_check_locked = true;
  pbl_test_assert_eq(pbl_syscon_update_bits(&s_syscon, 4, 0x0ff0, 0x1234), 0);
  pbl_test_assert_eq(s_regs[1], 0xff00f230);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(syscon, update_bits_read_error) {
  pbl_test_assert_eq(pbl_device_init(&s_syscon.dev), 0);
  s_read_ret = -EIO;
  pbl_test_assert_eq(pbl_syscon_update_bits(&s_syscon, 4, 0xff, 0x12), -EIO);
  pbl_test_assert_eq(s_writes, 0);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(syscon, update_bits_write_error) {
  pbl_test_assert_eq(pbl_device_init(&s_syscon.dev), 0);
  s_write_ret = -EACCES;
  pbl_test_assert_eq(pbl_syscon_update_bits(&s_syscon, 4, 0xff, 0x12), -EACCES);
  pbl_test_assert_eq(s_irq_depth, 0);
}

PBL_TEST(syscon, not_ready) {
  uint32_t val = 7;

  pbl_test_assert_eq(pbl_syscon_read(&s_syscon, 0, &val), -ENODEV);
  pbl_test_assert_eq(pbl_syscon_write(&s_syscon, 0, 1), -ENODEV);
  pbl_test_assert_eq(pbl_syscon_update_bits(&s_syscon, 0, 1, 1), -ENODEV);
  pbl_test_assert_eq(val, 7);
  pbl_test_assert_eq(s_writes, 0);
  pbl_test_assert_eq(s_irq_depth, 0);
}
