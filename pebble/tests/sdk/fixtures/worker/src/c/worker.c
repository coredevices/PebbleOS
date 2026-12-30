/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble_worker.h>

#ifdef __riscv
#include "riscv.h"
#else
#define FIXTURE_LOOPS 1
#endif

int main(void) {
  for (int i = 0; i < FIXTURE_LOOPS; i++) {
    worker_event_loop();
  }
}
