/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/heap.h>

#include <fake_pebble_tasks.h>
#include <pbl_test.h>
#include <pebble/applib/app_heap_util.h>
#include <stubs_app_state.h>

#define BLOCK_SIZE sizeof(unsigned long)

// Stubs
///////////////////////////////////////////////////////////

void MPU_xTaskResumeAll(void) {
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST(heap, should_handle_uniform_blocks) {
  // Smoke test:
  // - Alloc 15 uniform blocks
  // - Free 15 uniform blocks
  // - Alloc 15 uniform blocks
  const int heap_size_blocks = 30;
  int heap_size_bytes = BLOCK_SIZE * heap_size_blocks;
  void *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != nullptr);

  struct pbl_heap heap;

  // Test init
  pbl_heap_init(&heap, (void *)heap_space, (void *)(heap_space + heap_size_bytes), false);
  pbl_test_assert(heap.begin == heap_space);
  pbl_test_assert(heap.end == (heap_space + heap_size_bytes));
  pbl_test_assert(heap.current_size == 0);

  void *ptr = nullptr;

  // Alloc
  for (int i = 0; i < heap_size_blocks / 2; i++) {
    // printf("Allocating block=<%d>\n", i);
    //  Test malloc
    ptr = pbl_heap_alloc(&heap, sizeof(BLOCK_SIZE), 0);
    pbl_test_assert(ptr != nullptr);

    const int expected_remaining_blocks = heap_size_blocks - 2 * (i + 1);
    pbl_test_assert(expected_remaining_blocks >= 0);

    if (i == 14) {
      // Heap should now be full
      pbl_test_assert(heap.current_size == heap_size_bytes);
    } else {
      // Free block list should still be size 1
      pbl_test_assert(heap.current_size == 2 * BLOCK_SIZE * (i + 1));
    }

    // Block is allocated at the *end* of the heap
    uint8_t *expected_addr = (uint8_t *)heap_space + i * BLOCK_SIZE * 2 + BLOCK_SIZE;
    printf("Expected addr at=<%p>; got ptr to=<%p>\n", expected_addr, (uint8_t *)ptr);
    pbl_test_assert(expected_addr == ((uint8_t *)ptr));
  }

  ptr = pbl_heap_alloc(&heap, BLOCK_SIZE, 0);
  pbl_test_assert(ptr == nullptr);
  pbl_test_assert(heap.current_size == heap_size_blocks * BLOCK_SIZE);

  // Free
  // Reset ptr to first alloc'd element and iterate over all (uniform) elements
  ptr = ((uint8_t *)heap_space) + BLOCK_SIZE;
  for (int i = 0; i < heap_size_blocks / 2; i++) {
    pbl_heap_free(&heap, ptr, 0);
    pbl_test_assert(heap.current_size == (heap_size_blocks - (2 * (i + 1))) * BLOCK_SIZE);
    ptr += 2 * BLOCK_SIZE;
  }

  pbl_test_assert(heap.current_size == 0);

  // Alloc again to ensure free()'s worked
  for (int i = 0; i < heap_size_blocks / 2; i++) {
    // Test malloc
    ptr = pbl_heap_alloc(&heap, BLOCK_SIZE, 0);

    pbl_test_assert(ptr != nullptr);
    const int expected_remaining_blocks = heap_size_blocks - 2 * (i + 1);
    pbl_test_assert(expected_remaining_blocks >= 0);

    if (i == 14) {
      // Heap should now be full
      pbl_test_assert(heap.current_size == heap_size_bytes);
    } else {
      // Free block list should still be size 1
      pbl_test_assert(heap.current_size == 2 * BLOCK_SIZE * (i + 1));
    }
    // Block is allocated at the *end* of the heap
    uint8_t *expected_addr = (uint8_t *)heap_space + i * BLOCK_SIZE * 2 + BLOCK_SIZE;
    pbl_test_assert(expected_addr == ((uint8_t *)ptr));
  }
  pbl_test_assert(heap.begin == heap_space);

  ptr = pbl_heap_alloc(&heap, BLOCK_SIZE, 0);
  pbl_test_assert(ptr == nullptr);
  pbl_test_assert(heap.current_size == heap_size_blocks * BLOCK_SIZE);

  free(heap_space);
}

PBL_TEST(heap, realloc) {
  int heap_size_bytes = BLOCK_SIZE * 15;
  void *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != nullptr);

  struct pbl_heap heap;

  pbl_heap_init(&heap, (void *)heap_space, (void *)(heap_space + heap_size_bytes), false);
  pbl_test_assert(heap.begin == heap_space);

  unsigned int *ptr = nullptr;

  // Allocate a block, realloc to the same size, make sure data is the same.
  ptr = pbl_heap_alloc(&heap, sizeof(unsigned int) * 5, 0);
  for (int i = 0; i < 5; i++) {
    ptr[i] = i;
  }
  // Realloc, but OOM for requested size. Should return NULL...
  unsigned int *oom_ptr = pbl_heap_realloc(&heap, ptr, heap_size_bytes + 1, 0);
  pbl_test_assert_ptr_eq(oom_ptr, nullptr);
  // ... but leave original block untouched:
  ptr = pbl_heap_realloc(&heap, ptr, sizeof(unsigned int) * 5, 0);
  for (int i = 0; i < 5; i++) {
    pbl_test_assert(ptr[i] == i);
  }
  pbl_heap_free(&heap, ptr, 0);

  // Allocate a block, realloc to a larger size, make sure all data copied.
  ptr = pbl_heap_alloc(&heap, sizeof(unsigned int) * 5, 0);
  for (int i = 0; i < 5; i++) {
    ptr[i] = i;
  }
  ptr = pbl_heap_realloc(&heap, ptr, sizeof(unsigned int) * 10, 0);
  for (int i = 0; i < 5; i++) {
    pbl_test_assert(ptr[i] == i);
  }
  pbl_heap_free(&heap, ptr, 0);

  // Allocate a block, realloc to a smaller size, make data copied.
  ptr = pbl_heap_alloc(&heap, sizeof(unsigned int) * 10, 0);
  for (int i = 0; i < 10; i++) {
    ptr[i] = i;
  }
  ptr = pbl_heap_realloc(&heap, ptr, sizeof(unsigned int) * 5, 0);
  for (int i = 0; i < 5; i++) {
    pbl_test_assert(ptr[i] == i);
  }
  pbl_heap_free(&heap, ptr, 0);

  // realloc NULL:
  ptr = pbl_heap_realloc(&heap, nullptr, 10, 0);
  pbl_test_assert(ptr);
  pbl_heap_free(&heap, ptr, 0);
}

PBL_TEST(heap, should_handle_irregular_blocks) {
}

PBL_TEST(heap, unaligned_start_end) {
  // Make a little word aligned buffer to use as our heap.
  uintptr_t int_buffer[8];
  char *char_buffer = (char *)&int_buffer[0];

  {
    struct pbl_heap heap;
    pbl_heap_init(&heap, char_buffer + 1, char_buffer + 16, false);
    pbl_test_assert_eq(pbl_heap_size(&heap), 8);
    pbl_test_assert(pbl_heap_contains(&heap, char_buffer + 8));
    pbl_test_assert(pbl_heap_contains(&heap, char_buffer + 12));
    pbl_test_assert(!pbl_heap_contains(&heap, char_buffer + 2));
  }

  {
    struct pbl_heap heap;
    pbl_heap_init(&heap, char_buffer + 8, char_buffer + 21, false);
    pbl_test_assert_eq(pbl_heap_size(&heap), 8);
    pbl_test_assert(pbl_heap_contains(&heap, char_buffer + 8));
    pbl_test_assert(pbl_heap_contains(&heap, char_buffer + 12));
    pbl_test_assert(!pbl_heap_contains(&heap, char_buffer + 18));
  }
}

PBL_TEST(heap, _heap_bytes_free) {
  stub_pebble_tasks_set_current(PebbleTask_App);

  int heap_size_bytes = 1024;
  int malloc_size_bytes = 256;

  void *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != nullptr);

  // Retrieve application heap, allocate space for it.
  struct pbl_heap *heap = app_state_get_heap();
  pbl_heap_init(heap, (void *)heap_space, (void *)(heap_space + heap_size_bytes), false);
  pbl_test_assert(heap->begin == heap_space);

  int before_available = heap_bytes_free();

  unsigned int *ptr = nullptr;
  ptr = pbl_heap_alloc(heap, malloc_size_bytes, 0);
  memset(ptr, 'X', malloc_size_bytes);

  int after_available = heap_bytes_free();

  // make sure the two values are within 16 bytes (usually shoule be 0-8, but 16 for safety)
  pbl_test_assert(abs((before_available - malloc_size_bytes) - after_available) < 16);

  pbl_heap_free(heap, ptr, 0);
  free(heap_space);
}

PBL_TEST(heap, heap_bytes_used) {
  stub_pebble_tasks_set_current(PebbleTask_App);

  int heap_size_bytes = 1024;
  int malloc_size_bytes = 256;

  void *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != nullptr);

  // Retrieve application heap, allocate space for it.
  struct pbl_heap *heap = app_state_get_heap();
  pbl_heap_init(heap, (void *)heap_space, (void *)(heap_space + heap_size_bytes), false);
  pbl_test_assert(heap->begin == heap_space);

  int before_used = heap_bytes_used();

  unsigned int *ptr = nullptr;
  ptr = pbl_heap_alloc(heap, malloc_size_bytes, 0);
  memset(ptr, 'X', malloc_size_bytes);

  int after_used = heap_bytes_used();

  // make sure the two values are within 16 bytes (usually shoule be 0-8, but 16 for safety)
  pbl_test_assert(abs((before_used + malloc_size_bytes) - (after_used)) < 16);

  pbl_heap_free(heap, ptr, 0);
  free(heap_space);
}

PBL_TEST(heap, is_allocated) {
  stub_pebble_tasks_set_current(PebbleTask_App);

  const size_t heap_size_bytes = 2048;

  void *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != nullptr);

  // Retrieve application heap, allocate space for it.
  struct pbl_heap *heap = app_state_get_heap();
  pbl_heap_init(heap, (void *)heap_space, (void *)(heap_space + heap_size_bytes), false);
  pbl_test_assert(heap->begin == heap_space);

  // Allocate a few things
  const size_t malloc_size_bytes = 13;
  const size_t num_allocs = 10;
  void *allocs[num_allocs];
  for (size_t i = 0; i < num_allocs; ++i) {
    allocs[i] = pbl_heap_alloc(heap, malloc_size_bytes * i, 0);
  }

  void *needle = allocs[num_allocs / 2];
  pbl_test_assert(pbl_heap_is_allocated(heap, needle));

  void *bad_needle = allocs[num_allocs / 3] + 1;
  pbl_test_assert(!pbl_heap_is_allocated(heap, bad_needle));

  void *past_heap = (void *)heap->end + 1;
  pbl_test_assert(!pbl_heap_is_allocated(heap, past_heap));

  void *pre_heap = (void *)heap->begin - 1;
  pbl_test_assert(!pbl_heap_is_allocated(heap, pre_heap));

  void *freed_needle = allocs[num_allocs / 2];
  pbl_heap_free(heap, freed_needle, 0);
  pbl_test_assert(!pbl_heap_is_allocated(heap, freed_needle));

  free(heap_space);
}

static void prv_alloc_and_test_fuzz_on_free(bool enabled) {
  stub_pebble_tasks_set_current(PebbleTask_App);

  const size_t heap_size_bytes = 2048;

  void *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != nullptr);

  // Retrieve application heap, allocate space for it.
  struct pbl_heap *heap = app_state_get_heap();
  pbl_heap_init(heap, (void *)heap_space, (void *)(heap_space + heap_size_bytes), enabled);
  pbl_test_assert(heap->begin == heap_space);

  char *test_string = "data to store in heap";
  uint8_t *test = pbl_heap_alloc(heap, strlen(test_string), 0);
  memcpy(test, test_string, strlen(test_string));

  pbl_test_assert_eq(memcmp(test, test_string, strlen(test_string)), 0);
  pbl_heap_free(heap, test, 0);

  if (enabled) {
    // the memory was fuzz'ed, better not match
    pbl_test_assert(memcmp(test, test_string, strlen(test_string)) != 0);
  } else {
    // free'd data should match what was already there
    pbl_test_assert_eq(memcmp(test, test_string, strlen(test_string)), 0);
  }

  free(heap_space);
}

PBL_TEST(heap, fuzz_on_free) {
  prv_alloc_and_test_fuzz_on_free(true);
  prv_alloc_and_test_fuzz_on_free(false);
}

PBL_TEST(heap, largest_free_block_after_smaller_hole) {
  const unsigned int heap_size_bytes = 128 * BLOCK_SIZE;
  uint8_t *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != NULL);
  struct pbl_heap heap;
  pbl_heap_init(&heap, heap_space, heap_space + heap_size_bytes, false);

  void *first = pbl_heap_alloc(&heap, 3 * BLOCK_SIZE, 0);
  void *guard = pbl_heap_alloc(&heap, BLOCK_SIZE, 0);
  void *larger = pbl_heap_alloc(&heap, 9 * BLOCK_SIZE, 0);
  void *second_guard = pbl_heap_alloc(&heap, BLOCK_SIZE, 0);
  void *tail = pbl_heap_alloc(&heap, 109 * BLOCK_SIZE, 0);
  pbl_test_assert(first && guard && larger && second_guard && tail);

  pbl_heap_free(&heap, first, 0);
  pbl_heap_free(&heap, larger, 0);
  unsigned int used, free_bytes, max_free;
  pbl_heap_stats(&heap, &used, &free_bytes, &max_free);
  pbl_test_assert_eq(free_bytes, 14 * BLOCK_SIZE);
  pbl_test_assert_eq(max_free, 10 * BLOCK_SIZE);

  pbl_heap_free(&heap, guard, 0);
  pbl_heap_free(&heap, second_guard, 0);
  pbl_heap_free(&heap, tail, 0);
  pbl_heap_stats(&heap, &used, &free_bytes, &max_free);
  pbl_test_assert_eq(used, 0);
  pbl_test_assert_eq(free_bytes, heap_size_bytes);
  pbl_test_assert_eq(max_free, heap_size_bytes);
  free(heap_space);
}

PBL_TEST(heap, calloc_overflow) {
  const unsigned int heap_size_bytes = 32 * BLOCK_SIZE;
  uint8_t *heap_space = malloc(heap_size_bytes);
  pbl_test_assert(heap_space != NULL);
  struct pbl_heap heap;
  pbl_heap_init(&heap, heap_space, heap_space + heap_size_bytes, false);

  pbl_test_assert_ptr_eq(pbl_heap_calloc(&heap, SIZE_MAX, 2, 0), NULL);
  pbl_test_assert_ptr_eq(pbl_heap_calloc(&heap, (SIZE_MAX / 2) + 1, 2, 0), NULL);

  uint8_t *ptr = pbl_heap_calloc(&heap, 2, BLOCK_SIZE, 0);
  pbl_test_assert(ptr != NULL);
  for (size_t i = 0; i < 2 * BLOCK_SIZE; i++) {
    pbl_test_assert_eq(ptr[i], 0);
  }
  pbl_heap_free(&heap, ptr, 0);
  free(heap_space);
}
