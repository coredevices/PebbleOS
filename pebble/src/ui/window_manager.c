/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/app_window_click_glue.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_stack_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/syscall/syscall.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/modals/modal_manager.h>
#include <pebble/ui/window_manager.h>

typedef bool (*ModalWindowPredicate)(Window *window);

bool window_manager_is_app_window(Window *window) {
  PBL_ASSERTN(window && window->parent_window_stack);
  WindowStack *app_window_stack = app_state_get_window_stack();
  return (window->parent_window_stack == app_window_stack);
}

static bool prv_is_app_or_modal_predicate(ModalWindowPredicate callback, Window *window) {
  if (!(window && window->parent_window_stack)) {
    return false;
  } else if (window_manager_is_app_window(window)) {
    return (window == app_window_stack_get_top_window());
  }
  return callback(window);
}

bool window_manager_is_window_visible(Window *window) {
  return prv_is_app_or_modal_predicate(modal_manager_is_window_visible, window);
}

bool window_manager_is_window_focused(Window *window) {
  return prv_is_app_or_modal_predicate(modal_manager_is_window_focused, window);
}

Window *window_manager_get_top_window(void) {
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_window_stack_get_top_window();
  }
  return modal_manager_get_top_window();
}

WindowStack *window_manager_get_window_stack(ModalPriority priority) {
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_state_get_window_stack();
  }
  return modal_manager_get_window_stack(priority);
}

ClickManager *window_manager_get_window_click_manager(Window *window) {
  if (window_manager_is_app_window(window)) {
    return app_state_get_click_manager();
  }
  return modal_manager_get_click_manager();
}

RecognizerManager *window_manager_get_window_recognizer_manager(Window *window) {
#ifdef CONFIG_TOUCH
  if (window_manager_is_app_window(window)) {
    return app_state_get_recognizer_manager();
  }
  return modal_manager_get_recognizer_manager();
#else
  return nullptr;
#endif
}

struct TouchNavState *window_manager_get_touch_nav_state(void) {
#ifdef CONFIG_TOUCH
  if (pebble_task_get_current() == PebbleTask_App) {
    return app_state_get_touch_nav_state();
  }
  return modal_manager_get_touch_nav_state();
#else
  return nullptr;
#endif
}

void window_manager_window_will_push(Window *window) {
  // Legacy2 watchfaces assume their windows are fullscreen before being pushed, while others only
  // become so once pushed
  if (window_manager_is_app_window(window) && sys_app_is_watchface()) {
    window_set_fullscreen(window, true);
  }
}

void window_manager_window_removed_in_transition(Window *window) {
  if (!window_manager_is_app_window(window)) {
    compositor_transition_cancel();
  }
}
