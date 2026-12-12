/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/event_loop.h>

PBL_WEAK void main_work_call(CallbackEventCallback callback, void *data) {
  callback(data);
}

PBL_WEAK void main_work_call_copy(CallbackEventCallback fn, const void *data, size_t size) {
  fn((void *)data);
}

PBL_WEAK struct pbl_workq main_workq;
