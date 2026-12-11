/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/kernel/scratch.h>

#include <fake_mutex.h>
#include <fake_ram.h>
#include <pbl_test.h>

#define KIB 1024U

PBL_TEST_SETUP(scratch) {
  fake_ram_set_get_result(0);
}

PBL_TEST_TEARDOWN(scratch) {
  pbl_test_assert_eq(fake_ram_allocations(), 0);
  pbl_test_assert(!fake_ram_in_use());
  fake_mutex_assert_all_unlocked();
}

PBL_TEST(scratch, memory_in_use_while_allocated) {
  uint8_t *a = pbl_scratch_malloc(100);
  uint8_t *b = pbl_scratch_malloc(3000);

  pbl_test_assert(a && b);
  pbl_test_assert(fake_ram_in_use());
  memset(a, 1, 100);
  memset(b, 2, 3000);

  pbl_scratch_free(a);
  pbl_test_assert(fake_ram_in_use());
  pbl_test_assert_eq(b[2999], 2);
  pbl_scratch_free(b);
  pbl_test_assert(!fake_ram_in_use());
}

PBL_TEST(scratch, first_fit_and_reuse) {
  uint8_t *a = pbl_scratch_malloc(KIB + 1);
  uint8_t *b = pbl_scratch_malloc(10);
  uint8_t *c = pbl_scratch_malloc(KIB);
  struct pbl_scratch_stats stats;

  pbl_test_assert(a && b && c);
  pbl_test_assert_eq(b - a, 2 * KIB);
  pbl_test_assert_eq(c - b, KIB);
  pbl_scratch_get_stats(&stats);
  pbl_test_assert_eq(stats.used, 4 * KIB);
  pbl_test_assert_eq(stats.allocations, 3);
  pbl_test_assert_eq(stats.max_free, CONFIG_SCRATCH_HEAP_SIZE - 4 * KIB);

  // The hole takes what fits, the rest goes after
  pbl_scratch_free(b);
  pbl_test_assert(pbl_scratch_malloc(2 * KIB) == c + KIB);
  pbl_test_assert(pbl_scratch_malloc(KIB) == b);

  pbl_scratch_free(a);
  pbl_scratch_free(b);
  pbl_scratch_free(c);
  pbl_scratch_free(c + KIB);

  pbl_scratch_get_stats(&stats);
  pbl_test_assert_eq(stats.used, 0);
  pbl_test_assert_eq(stats.peak, 6 * KIB);
  pbl_test_assert_eq(stats.max_free, CONFIG_SCRATCH_HEAP_SIZE);
}

PBL_TEST(scratch, adjacent_blocks_are_freed_apart) {
  uint8_t *a = pbl_scratch_malloc(3 * KIB);
  uint8_t *b = pbl_scratch_malloc(2 * KIB);

  pbl_scratch_free(a);
  pbl_test_assert_eq(fake_ram_allocations(), 1);
  // b is untouched: the same room is there again, and no more
  pbl_test_assert(pbl_scratch_malloc(3 * KIB) == a);
  pbl_scratch_free(a);
  pbl_scratch_free(b);
}

PBL_TEST(scratch, no_room) {
  pbl_test_assert(!pbl_scratch_malloc(CONFIG_SCRATCH_HEAP_SIZE + 1));
  pbl_test_assert(!pbl_scratch_malloc(SIZE_MAX));
  pbl_test_assert(!pbl_scratch_malloc(0));
  pbl_test_assert(!fake_ram_in_use());

  uint8_t *a = pbl_scratch_malloc(CONFIG_SCRATCH_HEAP_SIZE);
  pbl_test_assert(a);
  pbl_test_assert(!pbl_scratch_malloc(1));
  pbl_scratch_free(a);
  pbl_scratch_free(NULL);
}

PBL_TEST(scratch, memory_that_does_not_power_on) {
  fake_ram_set_get_result(-EIO);
  pbl_test_assert(!pbl_scratch_malloc(10));
  pbl_test_assert_eq(fake_ram_allocations(), 0);

  fake_ram_set_get_result(0);
  void *a = pbl_scratch_malloc(10);
  pbl_test_assert(a);
  pbl_scratch_free(a);
}

PBL_TEST(scratch, zalloc) {
  uint8_t *a = pbl_scratch_zalloc(2000);

  pbl_test_assert(a);
  for (size_t i = 0; i < 2000; i++) {
    pbl_test_assert_eq(a[i], 0);
  }
  pbl_scratch_free(a);
}
