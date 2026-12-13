/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/platform.h>
#include <pebble/process_management/process_manager.h>

const PebbleProcessMd *PBL_WEAK sys_process_manager_get_current_process_md(void) {
  return nullptr;
}

ProcessAppSDKType PBL_WEAK sys_process_manager_get_current_process_sdk_type(void) {
  return ProcessAppSDKType_System;
}

bool PBL_WEAK sys_process_manager_get_current_process_uuid(Uuid *uuid_out) {
  return false;
}

bool PBL_WEAK process_manager_compiled_with_legacy3_sdk(void) {
  return false;
}

bool PBL_WEAK process_manager_expects_legacy_tm_gmtoff(void) {
  return false;
}

PlatformType PBL_WEAK process_manager_current_platform(void) {
  return PBL_PLATFORM_TYPE_CURRENT;
}

void PBL_WEAK process_manager_put_kill_process_event(PebbleTask task, bool gracefully) {
  return;
}

uint8_t PBL_WEAK process_manager_get_generation(PebbleTask task) {
  return 0;
}

bool PBL_WEAK process_manager_get_uuid(PebbleTask task, Uuid *uuid) {
  return false;
}

const void *PBL_WEAK process_manager_get_current_process_args(void) {
  return nullptr;
}

bool PBL_WEAK process_manager_send_event_to_process(PebbleTask task, PebbleEvent *e) {
  return true;
}

void PBL_WEAK process_manager_send_callback_event_to_process(PebbleTask task,
                                                             void (*callback)(void *data),
                                                             void *data) {
  callback(data);
}
