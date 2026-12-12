/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/event_loop.h>

PBL_WEAK void main_work_call(CallbackEventCallback callback, void *data) {
  callback(data);
}

PBL_WEAK bool main_work_try_call(CallbackEventCallback callback, void *data) {
  callback(data);
  return true;
}
