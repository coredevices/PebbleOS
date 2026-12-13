/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/window.h>

// As the application's, through what tests override
#ifdef CONFIG_TOUCH
struct TouchNavState *app_state_get_touch_nav_state(void);
struct TouchNavState *modal_manager_get_touch_nav_state(void);
RecognizerManager *app_state_get_recognizer_manager(void);
RecognizerManager *modal_manager_get_recognizer_manager(void);
#endif

PBL_WEAK RecognizerManager *window_manager_get_window_recognizer_manager(Window *window) {
#ifdef CONFIG_TOUCH
  return (pebble_task_get_current() == PebbleTask_App) ? app_state_get_recognizer_manager()
                                                       : modal_manager_get_recognizer_manager();
#else
  return nullptr;
#endif
}

PBL_WEAK struct TouchNavState *window_manager_get_touch_nav_state(void) {
#ifdef CONFIG_TOUCH
  return (pebble_task_get_current() == PebbleTask_App) ? app_state_get_touch_nav_state()
                                                       : modal_manager_get_touch_nav_state();
#else
  return nullptr;
#endif
}
