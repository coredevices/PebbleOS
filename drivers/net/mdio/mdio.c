/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/net/mdio.h>
#include <pbl/kernel/assert.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_mdio_class, "mdio");

int pbl_mdio_dev_init(const struct pbl_device *dev) {
  const struct pbl_mdio *mdio = PBL_CONTAINER_OF(dev, const struct pbl_mdio, dev);
  int ret;

  if (mdio->ops->init == nullptr) {
    return 0;
  }

  pbl_mutex_lock(&mdio->state->lock, PBL_FOREVER);
  ret = mdio->ops->init(mdio);
  pbl_mutex_unlock(&mdio->state->lock);

  return ret;
}

int pbl_mdio_read(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t *val) {
  int ret;

  if (addr >= PBL_MDIO_NUM_ADDRS || reg >= PBL_MDIO_NUM_REGS) {
    return -EINVAL;
  }

  PBL_ASSERTN(pbl_device_is_ready(&mdio->dev));
  pbl_mutex_lock(&mdio->state->lock, PBL_FOREVER);
  ret = mdio->ops->read(mdio, addr, reg, val);
  pbl_mutex_unlock(&mdio->state->lock);

  return ret;
}

int pbl_mdio_write(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t val) {
  int ret;

  if (addr >= PBL_MDIO_NUM_ADDRS || reg >= PBL_MDIO_NUM_REGS) {
    return -EINVAL;
  }

  PBL_ASSERTN(pbl_device_is_ready(&mdio->dev));
  pbl_mutex_lock(&mdio->state->lock, PBL_FOREVER);
  ret = mdio->ops->write(mdio, addr, reg, val);
  pbl_mutex_unlock(&mdio->state->lock);

  return ret;
}
