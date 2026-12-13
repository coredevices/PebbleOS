/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/resource.h>
#include <pebble/resource/resource.h>
#include <pebble/syscall/syscall.h>
#include <resource/resource_ids.auto.h>

uint32_t graphics_resource_get_app_store(void) {
  return sys_get_current_resource_num();
}

uint32_t graphics_resource_get_system_store(void) {
  return SYSTEM_APP;
}

bool graphics_resource_is_valid(uint32_t store, uint32_t id) {
  // The fallback font is built into the firmware rather than stored
  return (id == RESOURCE_ID_FONT_FALLBACK_INTERNAL) || sys_resource_is_valid(store, id);
}

bool graphics_resource_prepare(uint32_t store, uint32_t id) {
  // The system's resources live in a pack file, which is cached to be read
  return (store != SYSTEM_APP) || sys_resource_get_and_cache(store, id);
}

size_t graphics_resource_size(uint32_t store, uint32_t id) {
  return sys_resource_size(store, id);
}

size_t graphics_resource_read(uint32_t store, uint32_t id, size_t offset, void *buf, size_t size) {
  return sys_resource_load_range(store, id, offset, buf, size);
}
