/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/tick_timer.h>

PBL_WEAK struct observers tick_timer_observers;

PBL_WEAK void tick_timer_notify(void) {
}
