/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/process_management/app_install_types.h>

PBL_WEAK AppInstallId app_cache_get_next_eviction(void) {
  return 0;
}

PBL_WEAK void app_cache_init(void) {
  return;
}

PBL_WEAK int app_cache_add_entry(AppInstallId app_id) {
  return 0;
}

PBL_WEAK bool app_cache_entry_exists(AppInstallId app_id) {
  return true;
}

PBL_WEAK int app_cache_app_launched(AppInstallId app_id) {
  return 0;
}

PBL_WEAK int app_cache_remove_entry(AppInstallId app_id) {
  return 0;
}

PBL_WEAK void app_cache_flush(void) {
  return;
}
