/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/reset/driver.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>

PBL_DEVICE_CLASS_DEFINE(pbl_reset_controller_class, "reset");

static int prv_call(const struct pbl_reset *rst, bool deassert) {
  const struct pbl_reset_controller_ops *ops;
  int ret;

  if (!pbl_reset_is_connected(rst)) {
    return 0;
  }

  PBL_ASSERTN(pbl_device_is_ready(&rst->ctrl->dev));

  if (rst->id >= rst->ctrl->num_resets) {
    return -EINVAL;
  }

  ops = rst->ctrl->ops;
  pbl_irq_lock();
  ret = deassert ? ops->deassert(rst->ctrl, rst->id) : ops->assert(rst->ctrl, rst->id);
  pbl_irq_unlock();

  return ret;
}

int pbl_reset_init(const struct pbl_reset *rst) {
  if (!pbl_reset_is_connected(rst)) {
    return 0;
  }

  return pbl_device_init(&rst->ctrl->dev) == 0 ? 0 : -ENODEV;
}

int pbl_reset_assert(const struct pbl_reset *rst) {
  return prv_call(rst, false);
}

int pbl_reset_deassert(const struct pbl_reset *rst) {
  return prv_call(rst, true);
}

int pbl_reset_reset(const struct pbl_reset *rst) {
  int ret;

  ret = pbl_reset_assert(rst);
  if (ret != 0) {
    return ret;
  }

  return pbl_reset_deassert(rst);
}
