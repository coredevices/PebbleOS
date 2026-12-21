/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/xccela/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_xccela_class, "xccela");

int pbl_xccela_enable(const struct pbl_xccela *bus) {
  return bus->ops->enable(bus);
}

void pbl_xccela_disable(const struct pbl_xccela *bus) {
  bus->ops->disable(bus);
}

int pbl_xccela_get_rate(const struct pbl_xccela *bus, uint32_t *rate_hz) {
  return bus->ops->get_rate(bus, rate_hz);
}

int pbl_xccela_configure(const struct pbl_xccela *bus, const struct pbl_xccela_config *cfg,
                         uintptr_t *base) {
  return bus->ops->configure(bus, cfg, base);
}

int pbl_xccela_set_width(const struct pbl_xccela *bus, uint8_t width) {
  return bus->ops->set_width(bus, width);
}

int pbl_xccela_read_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t *val) {
  return bus->ops->read_reg(bus, reg, val);
}

int pbl_xccela_write_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t val) {
  return bus->ops->write_reg(bus, reg, val);
}

int pbl_xccela_reset(const struct pbl_xccela *bus) {
  return bus->ops->reset(bus);
}

int pbl_xccela_wake(const struct pbl_xccela *bus) {
  return bus->ops->wake(bus);
}
