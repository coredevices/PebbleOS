/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/tick_timer.h>

PBL_WEAK struct pbl_wire_channel tick_timer_chan;

PBL_WEAK void tick_timer_notify(void) {
}

PBL_WEAK void tick_timer_process_cleanup(PebbleTask task) {
}
