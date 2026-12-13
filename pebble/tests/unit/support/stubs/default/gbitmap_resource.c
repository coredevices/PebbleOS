/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/graphics/gtypes.h>

PBL_WEAK bool gbitmap_init_with_resource_system(GBitmap *bitmap, ResAppNum app_num,
                                                uint32_t resource_id) {
  return false;
}
