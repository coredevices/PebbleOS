/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/util/time.h>

#include <pebble/syscall/syscall.h>

struct pbl_tm *PBL_WEAK sys_localtime_r(const time_t *timep, struct pbl_tm *result) {
  return pbl_gmtime_r(timep, result);
}

ResAppNum PBL_WEAK sys_get_current_resource_num(void) {
  return 0;
}

size_t PBL_WEAK sys_resource_size(ResAppNum app_num, uint32_t handle) {
  return resource_size(app_num, handle);
}

size_t PBL_WEAK sys_resource_load_range(ResAppNum app_num, uint32_t id, uint32_t start_bytes,
                                        uint8_t *buffer, size_t num_bytes) {
  return resource_load_byte_range_system(app_num, id, start_bytes, buffer, num_bytes);
}

bool PBL_WEAK sys_resource_bytes_are_readonly(void *bytes) {
  return false;
}

const uint8_t *PBL_WEAK sys_resource_read_only_bytes(ResAppNum app_num, uint32_t resource_id,
                                                     size_t *num_bytes_out) {
  return nullptr;
}

uint32_t PBL_WEAK sys_resource_get_and_cache(ResAppNum app_num, uint32_t resource_id) {
  return resource_id;
}

bool PBL_WEAK sys_resource_is_valid(ResAppNum app_num, uint32_t resource_id) {
  return resource_is_valid(app_num, resource_id);
}

void PBL_WEAK sys_font_reload_font(FontInfo *fontinfo) {
  return;
}

GFont PBL_WEAK sys_font_get_system_font(const char *key) {
  return nullptr;
}

bool PBL_WEAK sys_font_get_language_font(uint32_t base_resource_id, uint8_t slot,
                                         FontInfo *font_out) {
  return false;
}

_Atomic uint32_t PBL_WEAK g_font_language_generation;

bool PBL_WEAK sys_accel_manager_data_unsubscribe(AccelManagerState *state) {
  return false;
}

AppInstallId PBL_WEAK sys_process_manager_get_current_process_id(void) {
  return (AppInstallId)(-1);
}

void PBL_WEAK sys_get_app_uuid(Uuid *uuid) {
}

bool PBL_WEAK sys_mic_banner_get_accessory_area(GRect *area_out) {
  *area_out = GRectZero;
  return false;
}

bool PBL_WEAK action_bar_layer_is_on_right(void) {
  return true;
}

PBL_WEAK void sys_current_process_schedule_callback(CallbackEventCallback async_cb, void *ctx) {
  async_cb(ctx);
}

PBL_WEAK time_t sys_get_time(void) {
  return 0;
}
