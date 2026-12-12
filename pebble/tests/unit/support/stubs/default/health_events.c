/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/activity/health_events.h>

PBL_WEAK struct observers health_event_observers;

PBL_WEAK void health_events_notify(const struct health_event *event) {
}

PBL_WEAK bool sys_health_events_get(void *id, struct health_event *event) {
  return false;
}

PBL_WEAK void sys_health_events_significant_update(void) {
}
