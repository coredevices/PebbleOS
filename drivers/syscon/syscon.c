/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/syscon/driver.h>
#include <pbl/kernel/irq.h>

PBL_DEVICE_CLASS_DEFINE(pbl_syscon_class, "syscon");

int pbl_syscon_read(const struct pbl_syscon *syscon, uint32_t offset, uint32_t *val) {
  if (!pbl_device_is_ready(&syscon->dev)) {
    return -ENODEV;
  }

  return syscon->ops->read(syscon, offset, val);
}

int pbl_syscon_write(const struct pbl_syscon *syscon, uint32_t offset, uint32_t val) {
  if (!pbl_device_is_ready(&syscon->dev)) {
    return -ENODEV;
  }

  return syscon->ops->write(syscon, offset, val);
}

int pbl_syscon_update_bits(const struct pbl_syscon *syscon, uint32_t offset, uint32_t mask,
                           uint32_t val) {
  uint32_t reg;
  int ret;

  if (!pbl_device_is_ready(&syscon->dev)) {
    return -ENODEV;
  }

  pbl_irq_lock();
  ret = syscon->ops->read(syscon, offset, &reg);
  if (ret == 0) {
    ret = syscon->ops->write(syscon, offset, (reg & ~mask) | (val & mask));
  }
  pbl_irq_unlock();

  return ret;
}
