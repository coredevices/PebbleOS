/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "process_heap.h"

#include <pbl/kernel/fatal.h>
#include <pbl/kernel/heap.h>

#include <pebble/applib/app_logging.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/pebble_process_md.h>

static void prv_warn_on_double_free(void *ptr) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "Double free detected on pointer <%p>", ptr);
}

static void prv_panic_on_double_free(void *ptr) {
  // Always log regardless of panicking on unprivileged apps. We don't send the
  // panic message out over APP_LOG correctly so if we didn't do this developers
  // wouldn't see the panic reason.
  APP_LOG(APP_LOG_LEVEL_ERROR, "Double free detected on pointer <%p>", ptr);
  pbl_panic("Double free detected on pointer <%p>", ptr);
}

static void prv_warn_on_heap_corruption(void *ptr) {
  // They're using 3.2 SDK or older, just let them off with a log message.
  APP_LOG(APP_LOG_LEVEL_ERROR, "Error: Heap corrupt around <%p>", ptr);
}

static void prv_panic_on_heap_corruption(void *ptr) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "Error: Heap corrupt around <%p>", ptr);
  pbl_panic("Error: Heap corrupt around <%p>", ptr);
}

static void prv_set_exception_handlers(struct pbl_heap *heap, const PebbleProcessMd *app_md) {
  // prior to version 2.1 of the firmware (app sdk version 5.2), we never had
  // double free detection in our heap and we would just silently ignore someone
  // trying to free an invalid pointer.  going forward we want to let our
  // developers know that this happened as firmly as possible.  if an app is
  // compiled with the old sdk, yell at them through a log message so we don't
  // break any existing apps. if the app is compiled with a new sdk after we
  // made this change, just crash their app.
  static const Version old_style_double_free_handling_version = {5, 1};
  const Version app_sdk_version = process_metadata_get_sdk_version(app_md);
  if (version_compare(app_sdk_version, old_style_double_free_handling_version) <= 0) {
    pbl_heap_set_double_free_handler(heap, prv_warn_on_double_free);
  } else {
    pbl_heap_set_double_free_handler(heap, prv_panic_on_double_free);
  }
  // We try to detect heap corruption by looking at segment headers and
  // comparing the sizes of and prevSizes of consecutive blocks.
  //
  // This isn't bulletproof, but it's better than nothing. It's possible that
  // corruption is happening that doesn't affect the block headers (eg. use of a
  // dangling pointer), or that the overflow data simply matches what we wanted
  // to check anyways.
  //
  // There is no risk of this producing false positives, as any header
  // inconsistency is invalid.
  //
  // For some strange reason, some apps seem to be able to withstand heap
  // corruption. An example of this is overwriting the prevSize heap member with
  // a 0. An app will survive fine like this as long as we don't need to
  // traverse the heap in reverse.
  //
  // Since some apps can continue to run without issue, rather than tearing
  // everything down and create a bad user experience, let's hope that
  // developers read the logs and fix their apps.
  static const Version old_style_heap_corruption_version = {5, 0x38};

  if (version_compare(app_sdk_version, old_style_heap_corruption_version) < 0) {
    // They're using 3.2 SDK or older, just let them off with a log message.
    pbl_heap_set_corruption_handler(heap, prv_warn_on_heap_corruption);
  } else {
    pbl_heap_set_corruption_handler(heap, prv_panic_on_heap_corruption);
  }
}

//! Process heaps don't actually have to be locked because they're the sole property of the
//! process and no other tasks should be touching them. All this function does is verify that
//! this condition is met before continuing without locking.
static void prv_heap_lock(void *ctx) {
  PBL_ASSERT_TASK((PebbleTask)(uintptr_t)ctx);
}

void process_heap_init(struct pbl_heap *heap, PebbleTask task, void *start, void *end,
                       bool enable_heap_fuzzing, const PebbleProcessMd *app_md) {
  pbl_heap_init(heap, start, end, enable_heap_fuzzing);
  pbl_heap_set_lock(heap, (struct pbl_heap_lock){
                            .lock = prv_heap_lock,
                            .ctx = (void *)(uintptr_t)task,
                          });
  prv_set_exception_handlers(heap, app_md);
}
