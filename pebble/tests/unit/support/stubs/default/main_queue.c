/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/main_queue.h>

void PBL_WEAK main_queue_call(pbl_work_call_fn_t fn, void *data) {
}

bool PBL_WEAK main_queue_try_call(pbl_work_call_fn_t fn, void *data) {
  return true;
}

void PBL_WEAK main_queue_call_after_process(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
}

void PBL_WEAK main_queue_call_from_process(pbl_work_call_fn_t fn, void *data) {
}

void PBL_WEAK main_queue_reset_process(PebbleTask task) {
}
