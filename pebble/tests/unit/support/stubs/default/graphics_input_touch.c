/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/input.h>
#include <pebble/syscall/syscall.h>

// As the application's, through what tests override
PBL_WEAK void graphics_input_set_action_bar(const GRect *frame, uint8_t icon_mask) {
#ifdef CONFIG_TOUCH
  sys_touch_set_action_bar(frame, icon_mask);
#endif
}
