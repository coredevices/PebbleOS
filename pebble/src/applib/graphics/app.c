/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/app.h>
#include <pebble/process_management/process_manager.h>

bool graphics_app_is_legacy2(void) {
  return process_manager_compiled_with_legacy2_sdk();
}
