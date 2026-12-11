/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/rand32.h>

#include <kernel/pebble_tasks.h>
#include <pbl_test.h>

// Stubs
///////////////////////////////////////////////////////////

PebbleTask pebble_task_get_current(void) {
  return PebbleTask_KernelMain; // System seed
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST(rand, smoke_test) {
#define RANDOM_CHECK_LENGTH 512

  uint32_t values[RANDOM_CHECK_LENGTH];
  for (size_t i = 0; i < RANDOM_CHECK_LENGTH; i++) {
    values[i] = pbl_rand32();
    for (size_t l = 0; l < i; l++) {
      printf("i,l: %zu,%zu\n", i, l);
      pbl_test_assert(values[i] != values[l]);
    }
  }
}
