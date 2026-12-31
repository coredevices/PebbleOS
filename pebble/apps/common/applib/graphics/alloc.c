/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/heap.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/graphics/animation/gbitmap_sequence.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/graphics/animation/property_animation_private.h>
#include <pebble/graphics/draw/alloc.h>
#include <pebble/graphics/text/text.h>
#include <pebble/process_state/app_state/app_state.h>

// Allocated at their own size, within the budget of the SDK apps
APPLIB_TYPE_SIZE(AnimationPrivate, 60, 76);
APPLIB_TYPE_SIZE(AnimationAuxState, 0, 32);
APPLIB_TYPE_SIZE(PropertyAnimationPrivate, 0, 144);
APPLIB_TYPE_SIZE(GBitmapSequence, 0, 88);
APPLIB_TYPE_SIZE(TextLayout, 24, 0);
APPLIB_TYPE_SIZE(TextLayoutExtended, 0, 40);

void *graphics_malloc(size_t size) {
  return applib_malloc(size);
}

void *graphics_zalloc(size_t size) {
  return applib_zalloc(size);
}

void graphics_free(void *ptr) {
  applib_resource_munmap_or_free(ptr);
}

void graphics_alloc_failed(size_t size) {
  // Only an unprivileged app gets here: the allocator leaves its failed allocations to the caller
  pbl_heap_oom(app_state_get_heap(), size, (uintptr_t)PBL_RETURN_ADDRESS(0));
}
