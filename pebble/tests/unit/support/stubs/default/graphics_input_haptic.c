/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/ui/vibes_private.h>
#include <pebble/graphics/ui/input.h>
#include <pebble/shell/prefs_syscalls.h>

// As the application's, through what tests override
PBL_WEAK void graphics_input_haptic(GraphicsHaptic haptic) {
  switch (haptic) {
    case GraphicsHaptic_Thud:
      vibes_play_effect(VibeEffect_Thud);
      break;
    case GraphicsHaptic_TouchTick:
      if (sys_touch_haptics_is_enabled()) {
        vibes_play_effect(VibeEffect_Tick);
      }
      break;
    case GraphicsHaptic_TouchPull:
      if (sys_touch_haptics_is_enabled()) {
        vibes_hold(70, 18);
      }
      break;
  }
}
