/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/input.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK bool graphics_input_touch_nav_enabled(void) {
#ifdef CONFIG_TOUCH
  return sys_touch_nav_enabled() || sys_touch_app_nav_active();
#else
  return false;
#endif
}
