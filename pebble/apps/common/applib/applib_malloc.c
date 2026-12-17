/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdckdint.h>
#include <string.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/syscall.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>

// Alloy apps run privileged, but their allocations must fail like any other 3rd party app's.
static bool prv_is_moddable_app(void) {
#ifdef CONFIG_MODDABLE_XS
  if (pebble_task_get_current() != PebbleTask_App) {
    return false;
  }
  const PebbleProcessMd *md = app_manager_get_current_app_md();
  return md && md->is_moddable_app;
#else
  return false;
#endif
}

// The heap of the process this runs for; the kernel's own UI uses the kernel heap.
static struct pbl_heap *prv_heap(void) {
  switch (pebble_task_get_current()) {
    case PebbleTask_App:
      return app_state_get_heap();
    case PebbleTask_Worker:
      return worker_state_get_heap();
    default:
      return pbl_malloc_heap();
  }
}

// Only 3rd party apps, which run unprivileged, are expected to handle running out of memory.
static void *prv_check(struct pbl_heap *heap, void *result, size_t size, uintptr_t caller) {
  if (!result && size && !pbl_is_user_context() && !prv_is_moddable_app()) {
    pbl_heap_oom(heap, size, caller);
  }
  return result;
}

static void *prv_malloc(size_t size, uintptr_t caller) {
  if (!size) {
    return NULL;
  }

  struct pbl_heap *heap = prv_heap();
  return prv_check(heap, pbl_heap_alloc(heap, size, caller), size, caller);
}

static void *prv_zalloc(size_t size, uintptr_t caller) {
  void *result = prv_malloc(size, caller);

  if (result) {
    memset(result, 0, size);
  }

  return result;
}

void *applib_malloc(size_t size) {
  return prv_malloc(size, (uintptr_t)PBL_RETURN_ADDRESS(0));
}

void *applib_zalloc(size_t size) {
  return prv_zalloc(size, (uintptr_t)PBL_RETURN_ADDRESS(0));
}

void *applib_calloc(size_t count, size_t size) {
  size_t total;

  if (ckd_mul(&total, count, size)) {
    return NULL;
  }
  return prv_zalloc(total, (uintptr_t)PBL_RETURN_ADDRESS(0));
}

// The _try variants return NULL on failure whoever calls them, for code that degrades gracefully.
void *applib_malloc_try(size_t size) {
  if (!size) {
    return NULL;
  }
  return pbl_heap_alloc(prv_heap(), size, (uintptr_t)PBL_RETURN_ADDRESS(0));
}

void *applib_zalloc_try(size_t size) {
  if (!size) {
    return NULL;
  }
  return pbl_heap_zalloc(prv_heap(), size, (uintptr_t)PBL_RETURN_ADDRESS(0));
}

void *applib_realloc(void *ptr, size_t size) {
  uintptr_t caller = (uintptr_t)PBL_RETURN_ADDRESS(0);

  struct pbl_heap *heap = prv_heap();
  return prv_check(heap, pbl_heap_realloc(heap, ptr, size, caller), size, caller);
}

void applib_free(void *ptr) {
  pbl_heap_free(prv_heap(), ptr, (uintptr_t)PBL_RETURN_ADDRESS(0));
}

size_t applib_type_size_get(size_t actual, size_t size_2x, size_t size_3x) {
  if (!pbl_is_user_context()) {
    return actual;
  }

  if (process_manager_compiled_with_legacy2_sdk()) {
    return size_2x;
  }

  return size_3x;
}

void *applib_type_alloc(size_t actual, size_t size_2x, size_t size_3x, bool zero) {
  const size_t size = applib_type_size_get(actual, size_2x, size_3x);
  const uintptr_t caller = (uintptr_t)PBL_RETURN_ADDRESS(0);

  return zero ? prv_zalloc(size, caller) : prv_malloc(size, caller);
}
