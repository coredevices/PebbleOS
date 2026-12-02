/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/hyperbus/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_hyperbus_class, "hyperbus");

int pbl_hyperbus_enable(const struct pbl_hyperbus *bus) {
  return bus->ops->enable(bus);
}

void pbl_hyperbus_disable(const struct pbl_hyperbus *bus) {
  bus->ops->disable(bus);
}

int pbl_hyperbus_get_rate(const struct pbl_hyperbus *bus, uint32_t *rate_hz) {
  return bus->ops->get_rate(bus, rate_hz);
}

int pbl_hyperbus_configure(const struct pbl_hyperbus *bus, const struct pbl_hyperbus_config *cfg,
                           uintptr_t *base) {
  return bus->ops->configure(bus, cfg, base);
}

int pbl_hyperbus_read_reg(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t *val) {
  return bus->ops->read_reg(bus, addr, val);
}

int pbl_hyperbus_write_reg(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t val) {
  return bus->ops->write_reg(bus, addr, val);
}

int pbl_hyperbus_wake(const struct pbl_hyperbus *bus) {
  return bus->ops->wake(bus);
}
