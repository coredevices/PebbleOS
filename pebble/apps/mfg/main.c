/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/core/event_loop.h>
#include <pebble/core/init.h>

int main(void) {
  pebble_init();
  launcher_main_loop();
  return 0;
}
