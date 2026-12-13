/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file stubs.c
//!
//! This file stubs out functionality that we don't want in PRF. Ideally this file wouldn't have
//! to exist because systems that were common to both PRF and normal firmware wouldn't try to
//! use something that only exists in normal, but we're not quite there yet.

#include <errno.h>

#include <pbl/util/uuid.h>

#include <pebble/core/events.h>
#include <pebble/popups/crashed_ui.h>
#include <pebble/popups/mic_banner.h>
#include <pebble/popups/notifications/notification_window.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/resource/resource_storage_file.h>
#include <pebble/services/light.h>
#include <pebble/services/notifications/alerts_private.h>
#include <pebble/services/notifications/do_not_disturb.h>
#include <pebble/services/persist.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>

void app_fetch_binaries(const Uuid *uuid, AppInstallId app_id, bool has_worker) {
}

void crashed_ui_show_worker_crash(AppInstallId install_id) {
}

void crashed_ui_show_forced_core_dump(void) {
}

void wakeup_popup_window(uint8_t missed_apps_count, uint8_t *missed_apps_banks) {
}

void watchface_set_default_install_id(AppInstallId id) {
}

void watchface_handle_button_event(PebbleEvent *e) {
}

PebblePhoneCaller *phone_call_util_create_caller(const char *number, const char *name) {
  return nullptr;
}

void alarm_set_snooze_delay(int delay_ms) {
}

const FileResourceData g_file_resource_stores[] = {};
const uint32_t g_num_file_resource_stores = 0;

void persist_service_client_open(const Uuid *uuid) {
}

void persist_service_client_close(const Uuid *uuid) {
}

struct pbl_settings_file *persist_service_lock_and_get_store(const Uuid *uuid) {
  return nullptr;
}

int persist_service_delete_file(const Uuid *uuid) {
  return -ENOTSUP;
}

void wakeup_enable(bool enable) {
}

bool phone_call_is_using_ANCS(void) {
  return true;
}

#include <pebble/services/app_cache.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/blob_db/pin_db.h>

int pin_db_delete_with_parent(const TimelineItemId *parent_id) {
  return -ENOTSUP;
}

int app_cache_add_entry(AppInstallId app_id, uint32_t total_size) {
  return -ENOTSUP;
}

int app_cache_remove_entry(AppInstallId id) {
  return -ENOTSUP;
}

int app_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  return -ENOTSUP;
}

int app_db_delete(const uint8_t *key, int key_len) {
  return -ENOTSUP;
}

AppInstallId app_db_check_next_unique_id(void) {
  return 0;
}

void app_db_enumerate_entries(AppDBEnumerateCb cb, void *data) {
}

AppInstallId app_db_get_install_id_for_uuid(const Uuid *uuid) {
  return 0;
}

int app_db_get_app_entry_for_install_id(AppInstallId app_id, AppDBEntry *entry) {
  return -ENOTSUP;
}

bool app_db_exists_install_id(AppInstallId app_id) {
  return false;
}

void timeline_item_destroy(TimelineItem *item) {
}

#include <pebble/process_management/process_loader.h>
void *process_loader_load(const PebbleProcessMd *app_md, PebbleTask task,
                          struct pbl_memory_segment *destination) {
  return app_md->main_func;
}

#include <pebble/services/process_management/app_storage.h>
AppStorageGetAppInfoResult app_storage_get_process_info(PebbleProcessInfo *app_info,
                                                        uint8_t *build_id_out,
                                                        PebblePlatformInfo *platform_info_out,
                                                        AppInstallId app_id, PebbleTask task) {
  return GET_APP_INFO_COULD_NOT_READ_FORMAT;
}

void app_storage_get_file_name(char *name, size_t buf_length, AppInstallId app_id,
                               PebbleTask task) {
  // Empty string
  *name = 0;
}

bool shell_prefs_get_clock_24h_style(void) {
  return true;
}

void shell_prefs_set_clock_24h_style(bool is_24h_style) {
}

bool shell_prefs_can_coredump_on_request() {
  // it would be good to have a core dump escape hatch in PRF
  return true;
}

// PRF has no preference storage, so the content size is fixed at the runtime platform default.
void system_theme_set_content_size(PreferredContentSize content_size) {
}

PreferredContentSize system_theme_get_content_size(void) {
  return system_theme_get_default_content_size_for_runtime_platform();
}

AlertMask alerts_get_mask(void) {
  return AlertMaskAllOff;
}

bool do_not_disturb_is_active(void) {
  return true;
}

GColor shell_prefs_get_theme_highlight_color(void) {
  return GColorBlack;
}

FontInfo *fonts_get_system_emoji_font_for_size(unsigned int font_height) {
  return nullptr;
}

int16_t timeline_peek_get_origin_y(void) {
  return PBL_DISPLAY_HEIGHT;
}

int16_t timeline_peek_get_obstruction_origin_y(void) {
  return PBL_DISPLAY_HEIGHT;
}

int16_t mic_banner_get_obstruction_origin_y(void) {
  return PBL_DISPLAY_HEIGHT;
}

bool mic_banner_get_accessory_area(GRect *area_out) {
  *area_out = GRectZero;
  return false;
}

void mic_banner_handle_process_kill(void) {
}

void timeline_peek_handle_process_start(void) {
}

void timeline_peek_handle_process_kill(void) {
}
