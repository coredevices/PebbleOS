/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/task_domains.h>

PBL_WEAK struct pbl_wire_domain *pebble_task_wire_domain(PebbleTask task) {
  return nullptr;
}

PBL_WEAK PebbleTask pebble_task_for_wire_domain(const struct pbl_wire_domain *domain) {
  return PebbleTask_Unknown;
}
