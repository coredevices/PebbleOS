/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/compiler.h>

#include <pebble/services/activity/health_events.h>

PBL_WEAK struct pbl_wire_channel health_event_chan;

PBL_WEAK void health_events_notify(const struct health_event *event) {
}

PBL_WEAK int sys_health_events_get(void *id, struct health_event *event) {
  return -ENOENT;
}
