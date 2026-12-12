/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <pbl/drivers/rng.h>
#include <pbl/kernel/time.h>

#include <pebble/core/task_init.h>

void task_init(void) {
  uint32_t seed;
  if (pbl_rng_read(RNG, &seed, sizeof(seed)) != 0) {
    // Fallback, time XOR'd with an approximation of the current stack pointer:
    seed = pbl_realtime() ^ (uintptr_t)&seed;
  }
  srand(seed);
}
