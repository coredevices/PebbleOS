/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble.h>

static volatile int s_duration = 42;

int main(void) {
  psleep(s_duration);
}
