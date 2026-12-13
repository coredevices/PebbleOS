/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/fatal.h>
#include <pbl/kernel/heap.h>

#include <pebble/applib/app_heap_util.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/process_state.h>

static struct pbl_heap *get_task_heap(void) {
  struct pbl_heap *heap = process_state_get_heap(pebble_task_get_current());
  if (!heap) {
    pbl_panic();
  }
  return heap;
}

size_t heap_bytes_used(void) {
  struct pbl_heap *heap = get_task_heap();
  return pbl_heap_used(heap);
}

size_t heap_bytes_free(void) {
  struct pbl_heap *heap = get_task_heap();
  return pbl_heap_size(heap) - pbl_heap_used(heap);
}
