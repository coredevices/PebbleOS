/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/popups/bluetooth_pairing_ui.h>
#include <pebble/services/idle_watchdog.h>
#include <pebble/shell/shell_event_loop.h>

void shell_event_loop_init(void) {
  bluetooth_pairing_ui_init();
  prf_idle_watchdog_init();
  prf_idle_watchdog_start();
}

void shell_event_loop_handle_event(PebbleEvent *e) {
}
