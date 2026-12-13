/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/resource.h>
#include <pebble/syscall/syscall.h>
#include <resource/resource_ids.auto.h>

// As the application's, through what tests override
PBL_WEAK bool graphics_resource_is_valid(uint32_t store, uint32_t id) {
  return (id == RESOURCE_ID_FONT_FALLBACK_INTERNAL) || sys_resource_is_valid(store, id);
}
