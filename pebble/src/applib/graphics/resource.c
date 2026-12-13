/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/resource.h>
#include <pebble/syscall/syscall.h>

uint32_t graphics_resource_get_app_store(void) {
  return sys_get_current_resource_num();
}

size_t graphics_resource_size(uint32_t store, uint32_t id) {
  return sys_resource_size(store, id);
}

size_t graphics_resource_read(uint32_t store, uint32_t id, size_t offset, void *buf, size_t size) {
  return sys_resource_load_range(store, id, offset, buf, size);
}
