/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/dac/driver.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_dac_class, "dac");

int pbl_dac_dev_init(const struct pbl_device *dev) {
  const struct pbl_dac *dac = PBL_CONTAINER_OF(dev, const struct pbl_dac, dev);
  int ret;

  if (dac->ops->init == nullptr) {
    return 0;
  }

  pbl_mutex_lock(&dac->state->lock, PBL_FOREVER);
  ret = dac->ops->init(dac);
  pbl_mutex_unlock(&dac->state->lock);

  return ret;
}

int pbl_dac_write(const struct pbl_dac_channel *channel, int32_t microvolt) {
  const struct pbl_dac *dac = channel->dac;
  int ret;

  if (!pbl_device_is_ready(&dac->dev)) {
    return -ENODEV;
  }

  if (channel->id >= dac->num_channels) {
    return -EINVAL;
  }

  pbl_mutex_lock(&dac->state->lock, PBL_FOREVER);
  ret = dac->ops->write(dac, channel->id, microvolt);
  pbl_mutex_unlock(&dac->state->lock);

  return ret;
}
