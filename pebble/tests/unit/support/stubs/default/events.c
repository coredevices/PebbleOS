/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/events.h>
#include <pebble/core/main_queue.h>

void PBL_WEAK event_put(PebbleEvent *event) {
}

void PBL_WEAK event_put_from_app(PebbleEvent *event) {
}

void PBL_WEAK event_put_from_process(PebbleTask task, PebbleEvent *event) {
}

bool PBL_WEAK event_try_put_from_process(PebbleTask task, PebbleEvent *event) {
  return true;
}

void PBL_WEAK event_reset_from_process_queue(PebbleTask task) {
}

void PBL_WEAK main_queue_call_from_process(pbl_work_call_fn_t fn, void *data) {
}
