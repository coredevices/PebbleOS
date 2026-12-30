/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/event_loop.h>

PBL_WEAK void main_work_call(pbl_work_call_fn_t callback, void *data) {
  callback(data);
}

PBL_WEAK void main_work_call_copy(pbl_work_call_fn_t fn, const void *data, size_t size) {
  fn((void *)data);
}

PBL_WEAK struct pbl_workq main_workq;
