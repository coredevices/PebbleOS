/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/timer/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_clocksource_class, "clocksource");
PBL_DEVICE_CLASS_DEFINE(pbl_clockevent_class, "clockevent");

int pbl_clocksource_init(const struct pbl_clocksource *cs) {
  return pbl_device_init(&cs->dev);
}

uint32_t pbl_clocksource_read(const struct pbl_clocksource *cs) {
  return cs->ops->read(cs);
}

uint32_t pbl_clocksource_get_mask(const struct pbl_clocksource *cs) {
  return cs->mask;
}

int pbl_clockevent_init(const struct pbl_clockevent *ce) {
  return pbl_device_init(&ce->dev);
}

void pbl_clockevent_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  ce->ops->set_next(ce, delta);
}

uint32_t pbl_clockevent_get_min_delta(const struct pbl_clockevent *ce) {
  return ce->min_delta;
}

uint32_t pbl_clockevent_get_max_delta(const struct pbl_clockevent *ce) {
  return ce->max_delta;
}
