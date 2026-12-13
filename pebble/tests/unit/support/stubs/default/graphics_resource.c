/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/resource.h>
#include <pebble/resource/resource.h>
#include <pebble/syscall/syscall.h>

PBL_WEAK uint32_t graphics_resource_get_app_store(void) {
  return sys_get_current_resource_num();
}

PBL_WEAK uint32_t graphics_resource_get_system_store(void) {
  return SYSTEM_APP;
}

PBL_WEAK bool graphics_resource_prepare(uint32_t store, uint32_t id) {
  return (store != SYSTEM_APP) || sys_resource_get_and_cache(store, id);
}

PBL_WEAK size_t graphics_resource_size(uint32_t store, uint32_t id) {
  return sys_resource_size(store, id);
}

PBL_WEAK size_t graphics_resource_read(uint32_t store, uint32_t id, size_t offset, void *buf,
                                       size_t size) {
  return sys_resource_load_range(store, id, offset, buf, size);
}
