/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/battery_state_service_private.h>
#include <pebble/applib/connection_service_private.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/tick_timer_service_private.h>
#include <pebble/graphics/ui/app_window_stack.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_manager.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/graphics/ui/window_stack_private.h>
#include <pebble/ui/modals/modal_manager.h>

// Stubs
////////////////////////////////////

#include <pebble/shell/system_theme.h>
#include <stubs_app_state.h>

// Fakes
////////////////////////////////////

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/malloc.h>

#include <fake_animation.h>
#include <fake_events.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>

// Static Variables
////////////////////////////////////

static int16_t s_load_count = 0;
static int16_t s_unload_count = 0;
static int16_t s_appear_count = 0;
static int16_t s_disappear_count = 0;

static Window *s_last_click_configured_window;

static bool s_app_idle = false;

// Overrides
////////////////////////////////////

void battery_state_service_state_init(BatteryStateServiceState *state) {
  return;
}

void connection_service_state_init(ConnectionServiceState *state) {
}

void tick_timer_service_state_init(TickTimerServiceState *state) {
  return;
}

void framebuffer_clear(FrameBuffer *f) {
  return;
}

void launcher_task_add_callback(void (*callback)(void *data), void *data) {
  callback(data);
}

void app_idle_timeout_pause(void) {
  s_app_idle = true;
}

void app_idle_timeout_resume(void) {
  s_app_idle = false;
}

bool app_install_id_from_app_db(AppInstallId id) {
  return false;
}

void framebuffer_dirty_all(FrameBuffer *f) {
  return;
}

void framebuffer_mark_dirty_rect(FrameBuffer *f, GRect rect) {
  return;
}

bool layer_is_status_bar_layer(Layer *layer) {
  return false;
}

void status_bar_layer_render(GContext *ctx, const GRect *bounds, void *config) {
  return;
}

GDrawState graphics_context_get_drawing_state(GContext *ctx) {
  GDrawState state;
  memset(&state, 0, sizeof(GDrawState));
  return state;
}

void graphics_context_set_drawing_state(GContext *ctx, GDrawState draw_state) {
  return;
}

bool compositor_is_animating(void) {
  return false;
}

void *compositor_modal_transition_to_modal_get(bool dest) {
  return nullptr;
}

void compositor_modal_render_ready(void) {
}

void compositor_transition_cancel(void) {
}

bool sys_app_is_watchface(void) {
  return false;
}

void click_manager_init(ClickManager *click_manager) {
  return;
}

void click_manager_clear(ClickManager *click_manager) {
  return;
}

void click_manager_reset(ClickManager *click_manager) {
  return;
}

void watchface_reset_click_manager(void) {
  return;
}

Animation *window_transition_default_pop_create_animation(WindowTransitioningContext *context) {
  window_transition_context_disappear(context);
  window_transition_context_appear(context);
  return animation_create();
}

const WindowTransitionImplementation window_transition_default_pop_implementation = {
  .create_animation = window_transition_default_pop_create_animation,
};

const WindowTransitionImplementation *window_transition_get_default_pop_implementation() {
  return &window_transition_default_pop_implementation;
}

Animation *window_transition_default_push_create_animation(WindowTransitioningContext *context) {
  window_transition_context_disappear(context);
  window_transition_context_appear(context);
  return animation_create();
}

const WindowTransitionImplementation window_transition_default_push_implementation = {
  .create_animation = window_transition_default_push_create_animation,
};

const WindowTransitionImplementation *window_transition_get_default_push_implementation() {
  return &window_transition_default_push_implementation;
}

Animation *window_transition_none_create_animation(WindowTransitioningContext *context) {
  window_transition_context_disappear(context);
  window_transition_context_appear(context);
  return animation_create();
}

const WindowTransitionImplementation g_window_transition_none_implementation = {
  .create_animation = window_transition_none_create_animation,
};

void compositor_transition(const CompositorTransition *type) {
  Window *window = modal_manager_get_top_window();
  if (window) {
    GContext ctx;
    memset(&ctx, 0, sizeof(GContext));
    modal_manager_render(&ctx);
  }
}

void app_click_config_setup_with_window(ClickManager *click_manager, struct Window *window) {
  s_last_click_configured_window = window;
}

// Helpers
////////////////////////////////////
static int16_t prv_get_load_unload_count(void) {
  return s_load_count - s_unload_count;
}

static int16_t prv_get_appear_disappear_count(void) {
  return s_appear_count - s_disappear_count;
}

static void prv_reset_counts(void) {
  s_load_count = 0;
  s_unload_count = 0;
  s_appear_count = 0;
  s_disappear_count = 0;
}

static void prv_click_config_provider(void *context) {
  return;
}

static void prv_window_appear(Window *window) {
  pbl_test_check(window);
  pbl_test_assert_eq(window->on_screen, true);
  s_appear_count++;
  pbl_test_check(s_appear_count >= 1);
}

static void prv_window_disappear(Window *window) {
  pbl_test_check(window);
  pbl_test_assert_eq(window->on_screen, false);
  s_disappear_count++;
  pbl_test_check(s_appear_count >= 0);
}

static void prv_window_load(Window *window) {
  pbl_test_check(window);
  pbl_test_assert_eq(window->on_screen, true);
  s_load_count++;
}

static void prv_window_unload(Window *window) {
  pbl_test_check(window);
  pbl_test_assert_eq(window->on_screen, false);
  s_unload_count++;
  window_destroy(window);
}

static void prv_push_window_load(Window *window) {
  prv_window_load(window);
  Window *new_window = window_create();
  window_set_window_handlers(
      new_window, &(WindowHandlers){.load = prv_window_load, .unload = prv_window_unload});

  pbl_test_check(window->parent_window_stack);
  pbl_test_assert_eq(window->on_screen, true);
  pbl_test_assert_eq(window->is_loaded, false);

  window_stack_push(window->parent_window_stack, new_window, true);
}

static void prv_pop_window_load(Window *window) {
  prv_window_load(window);

  pbl_test_check(window->parent_window_stack);
  pbl_test_assert_eq(window->on_screen, true);
  pbl_test_assert_eq(window->is_loaded, false);

  window_stack_pop(window->parent_window_stack, true);
}

static void prv_push_window_unload(Window *window) {
  WindowStack *stack = window->parent_window_stack;

  prv_window_unload(window);

  Window *new_window = window_create();
  window_set_window_handlers(new_window, &(WindowHandlers){
                                           .load = prv_window_load,
                                           .unload = prv_window_unload,
                                           .appear = prv_window_appear
                                         });

  pbl_test_check(stack);
  pbl_test_check(new_window);

  window_stack_push(stack, new_window, true);
}

static void prv_pop_window_unload(Window *window) {
  window_stack_remove(window, true);
  prv_window_unload(window);
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(window_stack) {
  s_last_click_configured_window = nullptr;

  WindowStack *stack = app_state_get_window_stack();
  *stack = (WindowStack){};

  modal_manager_reset();

  prv_reset_counts();

  stub_pebble_tasks_set_current(PebbleTask_Main);
}

PBL_TEST_TEARDOWN(window_stack) {
  stub_pebble_tasks_set_current(PebbleTask_App);

  app_window_stack_pop_all(false);

  stub_pebble_tasks_set_current(PebbleTask_Main);

  modal_manager_pop_all();

  fake_animation_cleanup();

  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
}

// Tests
////////////////////////////////////

PBL_TEST(window_stack, basic_app_push) {
  Window *window = window_create();

  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(app_state_get_window_stack());
  pbl_test_check(!app_state_get_window_stack()->list_head);

  app_window_stack_push(window, true);

  pbl_test_assert_eq(app_window_stack_count(), 1);

  app_window_stack_pop(true);

  pbl_test_assert_eq(app_window_stack_count(), 0);

  window_destroy(window);
}

PBL_TEST(window_stack, basic_modal_push) {
  Window *window = window_create();
  WindowStack *window_stack = modal_manager_get_window_stack(ModalPriorityGeneric);

  pbl_test_check(window_stack);
  pbl_test_check(!window_stack->list_head);

  window_stack_push(window_stack, window, true);

  pbl_test_assert_eq(window_stack_count(window_stack), 1);

  window_stack_pop(window_stack, true);

  pbl_test_assert_eq(window_stack_count(window_stack), 0);

  window_destroy(window);
}

PBL_TEST(window_stack, basic_window_pop) {
  Window *window1 = window_create();
  Window *window2 = window_create();

  // Switch to app state to push windows to the Application window stack
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(app_state_get_window_stack());
  pbl_test_check(!app_state_get_window_stack()->list_head);

  app_window_stack_push(window1, true);

  pbl_test_assert_eq(app_window_stack_count(), 1);
  pbl_test_assert_eq(window1->on_screen, true);

  app_window_stack_push(window2, true);

  pbl_test_assert_eq(app_window_stack_count(), 2);
  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window2->on_screen, true);

  app_window_stack_pop(true);

  pbl_test_assert_eq(window1->on_screen, true);
  pbl_test_assert_eq(window2->on_screen, false);

  app_window_stack_pop(true);

  pbl_test_assert_eq(window1->on_screen, false);

  window_destroy(window1);
  window_destroy(window2);
}

PBL_TEST(window_stack, basic_window_pop_under) {
  Window *window1 = window_create();
  Window *window2 = window_create();

  // Switch to app state to push windows to the Application window stack
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(app_state_get_window_stack());
  pbl_test_check(!app_state_get_window_stack()->list_head);

  app_window_stack_push(window1, true);

  pbl_test_assert_eq(app_window_stack_count(), 1);
  pbl_test_assert_eq(window1->on_screen, true);

  app_window_stack_push(window2, true);

  pbl_test_assert_eq(app_window_stack_count(), 2);
  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window2->on_screen, true);

  app_window_stack_remove(window1, false);

  pbl_test_assert_eq(app_window_stack_count(), 1);
  pbl_test_assert_eq(window2->on_screen, true);
  pbl_test_assert_eq(window1->on_screen, false);

  app_window_stack_remove(window2, false);

  pbl_test_assert_eq(app_window_stack_count(), 0);
  pbl_test_assert_eq(window2->on_screen, false);
  pbl_test_assert_eq(window1->on_screen, false);

  window_destroy(window1);
  window_destroy(window2);
}

PBL_TEST(window_stack, pop_all) {
  WindowStack *stack = modal_manager_get_window_stack(ModalPriorityGeneric);
  Window *windows[3];

  for (uint8_t idx = 0; idx < 3; idx++) {
    windows[idx] = window_create();
  }

  window_stack_push(stack, windows[0], true);
  pbl_test_assert_eq(window_stack_count(stack), 1);
  pbl_test_assert_eq(windows[0]->on_screen, true);

  window_stack_push(stack, windows[1], true);
  pbl_test_assert_eq(window_stack_count(stack), 2);
  pbl_test_assert_eq(windows[0]->on_screen, false);
  pbl_test_assert_eq(windows[1]->on_screen, true);

  window_stack_push(stack, windows[2], true);
  pbl_test_assert_eq(window_stack_count(stack), 3);
  pbl_test_assert_eq(windows[0]->on_screen, false);
  pbl_test_assert_eq(windows[1]->on_screen, false);
  pbl_test_assert_eq(windows[2]->on_screen, true);

  window_stack_pop_all(stack, true);

  pbl_test_assert_eq(window_stack_count(stack), 0);
  pbl_test_assert_eq(windows[0]->on_screen, false);
  pbl_test_assert_eq(windows[1]->on_screen, false);
  pbl_test_assert_eq(windows[2]->on_screen, false);

  for (uint8_t idx = 0; idx < 3; idx++) {
    window_destroy(windows[idx]);
  }
}

PBL_TEST(window_stack, insert_next) {
  Window *window1 = window_create();
  Window *window2 = window_create();

  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(app_state_get_window_stack());
  pbl_test_check(!app_state_get_window_stack()->list_head);

  app_window_stack_push(window1, true);

  pbl_test_assert_eq(app_window_stack_count(), 1);
  pbl_test_assert_eq(window1->on_screen, true);

  app_window_stack_insert_next(window2);

  pbl_test_assert_eq(app_window_stack_count(), 2);
  pbl_test_assert_eq(window1->on_screen, true);
  pbl_test_assert_eq(window2->on_screen, false);

  app_window_stack_pop(true);

  pbl_test_assert_eq(app_window_stack_count(), 1);
  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window2->on_screen, true);

  app_window_stack_pop(true);

  pbl_test_assert_eq(app_window_stack_count(), 0);
  pbl_test_assert_eq(window2->on_screen, false);

  window_destroy(window1);
  window_destroy(window2);
}

// Description:
// During the push of a window, we push another window in the load handler of
// the window being pushed.  This causes the loading window to disappear from
// the screen (before it even appeared) and become subverted by the new window.
PBL_TEST(window_stack, push_during_window_load) {
  Window *window = window_create();
  window_set_window_handlers(window, &(WindowHandlers){
                                       .load = prv_push_window_load,
                                       .unload = prv_window_unload,
                                       .appear = prv_window_appear,
                                       .disappear = prv_window_disappear
                                     });

  WindowStack *stack = app_state_get_window_stack();

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(stack);
  pbl_test_assert_eq(window_stack_count(stack), 0);

  window_stack_push(stack, window, true);

  pbl_test_assert_eq(window_stack_count(stack), 2);
  pbl_test_assert_eq(prv_get_load_unload_count(), 2);
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 0);

  pbl_test_check(((WindowStackItem *)stack->list_head)->window != window);

  window_stack_pop_all(stack, false);

  pbl_test_assert_eq(window_stack_count(stack), 0);
  pbl_test_assert_eq(prv_get_load_unload_count(), 0);
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 0);
}

// Description:
// This test ensures that when we push windows onto modal window stacks, that
// only the appropriate window is visible at a given time.
PBL_TEST(window_stack, modal_priority) {
  Window *windows[NumModalPriorities];
  WindowStack *window_stacks[NumModalPriorities];
  ModalPriority idx = ModalPriorityInvalid;

  do {
    ++idx;
    windows[idx] = window_create();
    window_set_window_handlers(windows[idx], &(WindowHandlers){.unload = prv_window_unload});
    window_stacks[idx] = modal_manager_get_window_stack(idx);
  } while (idx < NumModalPriorities - 1);

  idx = ModalPriorityInvalid;

  do {
    ++idx;
    window_stack_push(window_stacks[idx], windows[idx], false);

    pbl_test_assert_eq(window_stack_count(window_stacks[idx]), 1);
    pbl_test_assert_eq(windows[idx]->on_screen, true);

    // All windows below the current priority should now not be on the screen
    // as the modal has subverted them.
    ModalPriority sub_idx = idx;
    do {
      sub_idx--;
      if (sub_idx == ModalPriorityInvalid) {
        break;
      }
      pbl_test_assert_eq(window_stack_count(window_stacks[sub_idx]), 1);
      pbl_test_assert_eq(windows[sub_idx]->on_screen, false);
    } while (true);
  } while (idx < NumModalPriorities - 1);
}

PBL_TEST(window_stack, modal_properties_transparent) {
  const int num_windows_per_stack = 2;
  Window *windows[NumModalPriorities][num_windows_per_stack];
  WindowStack *window_stacks[NumModalPriorities];

  for (ModalPriority idx = ModalPriorityMin; idx < NumModalPriorities; idx++) {
    window_stacks[idx] = modal_manager_get_window_stack(idx);
    for (int i = 0; i < num_windows_per_stack; i++) {
      windows[idx][i] = window_create();
    }
  }

  // The following checks use integer priorities to clearly indicate stack order
  // We check to make sure the first occurrence of integer values are less than NumModalPriorities

  // Test: No top window does not result in Exists
  // Test: No top window results in Transparent and Unfocused
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Transparent | ModalProperty_Unfocused);

  // Add priority 0 (discreet) opaque window 0
  pbl_test_assert(NumModalPriorities > 0);
  window_stack_push(window_stacks[0], windows[0][0], false);

  // A discreet window just went on-screen
  // Test: Discreet windows have no compositor transition
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Exists | ModalProperty_RenderRequested);

  window_stack_remove(windows[0][0], false);

  // Add priority 2 opaque window 0
  pbl_test_assert(NumModalPriorities > 2);
  window_stack_push(window_stacks[2], windows[2][0], false);

  // An opaque window just went on-screen
  // Test: A top window results in Exists
  // Test: One opaque top window removes Transparent and Unfocused
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(), ModalProperty_Exists |
                                                         ModalProperty_CompositorTransitions |
                                                         ModalProperty_RenderRequested);
  pbl_test_assert_eq(windows[2][0]->on_screen, true);
  pbl_test_assert_eq(windows[2][0]->is_click_configured, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[2][0]);

  // Add priority 2 transparent window 1
  window_set_transparent(windows[2][1], true);
  window_stack_push(window_stacks[2], windows[2][1], false);

  // A transparent window is now the top window
  // Test: Opaque windows that are not the top window have no affect on transparency
  // Test: One transparent top window results in Transparent
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Exists | ModalProperty_CompositorTransitions |
                         ModalProperty_RenderRequested | ModalProperty_Transparent);
  // Checks are listed from top to bottom
  pbl_test_assert_eq(windows[2][1]->on_screen, true);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, true);
  pbl_test_assert_eq(windows[2][0]->on_screen, false);
  pbl_test_assert_eq(windows[2][0]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[2][1]);

  // Add priority 3 opaque window 0
  pbl_test_assert(NumModalPriorities > 3);
  window_stack_push(window_stacks[3], windows[3][0], false);

  // An opaque top window of a different stack is now obstructing the transparent top window
  // Top here throughout means that it is the top window of the window stack it is in
  // Test: An opaque top window above a transparent top window removes Transparent
  //       i.e. A transparent top window below an opaque top window does not result in Transparent
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(), ModalProperty_Exists |
                                                         ModalProperty_CompositorTransitions |
                                                         ModalProperty_RenderRequested);
  pbl_test_assert_eq(windows[3][0]->on_screen, true);
  pbl_test_assert_eq(windows[3][0]->is_click_configured, true);
  pbl_test_assert_eq(windows[2][1]->on_screen, false);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[3][0]);

  // Add priority 3 transparent window 1
  window_set_transparent(windows[3][1], true);
  window_stack_push(window_stacks[3], windows[3][1], false);

  // A transparent window is now the top window, and there is another transparent window below
  // Test: Multiple transparent top windows result in Transparent
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Exists | ModalProperty_CompositorTransitions |
                         ModalProperty_RenderRequested | ModalProperty_Transparent);
  pbl_test_assert_eq(windows[3][1]->on_screen, true);
  pbl_test_assert_eq(windows[3][1]->is_click_configured, true);
  pbl_test_assert_eq(windows[3][0]->on_screen, false);
  pbl_test_assert_eq(windows[3][0]->is_click_configured, false);
  pbl_test_assert_eq(windows[2][1]->on_screen, true);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[3][1]);

  // Add priority 1 opaque window 0
  pbl_test_assert(NumModalPriorities > 1);
  window_stack_push(window_stacks[1], windows[1][0], false);

  // An opaque top window is now below two transparent top windows
  // Test: An opaque top window below a transparent top window removes Transparent
  //       i.e. A transparent top window above an opaque top window does not result in Transparent
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(), ModalProperty_Exists |
                                                         ModalProperty_CompositorTransitions |
                                                         ModalProperty_RenderRequested);
  pbl_test_assert_eq(windows[3][1]->on_screen, true);
  pbl_test_assert_eq(windows[3][1]->is_click_configured, true);
  pbl_test_assert_eq(windows[2][1]->on_screen, true);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_eq(windows[1][0]->on_screen, true);
  pbl_test_assert_eq(windows[1][0]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[3][1]);

  for (ModalPriority idx = ModalPriorityMin; idx < NumModalPriorities; idx++) {
    for (int i = 0; i < num_windows_per_stack; i++) {
      window_stack_remove(windows[idx][i], false);
      window_destroy(windows[idx][i]);
    }
  }
}

PBL_TEST(window_stack, modal_properties_unfocused) {
  const int num_windows_per_stack = 2;
  Window *windows[NumModalPriorities][num_windows_per_stack];
  WindowStack *window_stacks[NumModalPriorities];

  for (ModalPriority idx = ModalPriorityMin; idx < NumModalPriorities; idx++) {
    window_stacks[idx] = modal_manager_get_window_stack(idx);
    for (int i = 0; i < num_windows_per_stack; i++) {
      windows[idx][i] = window_create();
    }
  }

  // The following checks use integer priorities to clearly indicate stack order
  // We check to make sure the first occurrence of integer values are less than NumModalPriorities

  // Test: No top window does not result in Exists
  // Test: No top window results in Transparent and Unfocused
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Transparent | ModalProperty_Unfocused);

  // Add priority 2 opaque window 0
  pbl_test_assert(NumModalPriorities > 2);
  window_stack_push(window_stacks[2], windows[2][0], false);

  // Add priority 2 unfocusable window 1
  window_set_focusable(windows[2][1], false);
  window_stack_push(window_stacks[2], windows[2][1], false);

  // An unfocusable window is now the top window
  // Test: Opaque windows that are not the top window have no affect on unfocusable
  // Test: One unfocusable top window results in Unfocused
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Exists | ModalProperty_CompositorTransitions |
                         ModalProperty_RenderRequested | ModalProperty_Unfocused);
  // Checks are listed from top to bottom
  pbl_test_assert_eq(windows[2][1]->on_screen, true);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_eq(windows[2][0]->on_screen, false);
  pbl_test_assert_eq(windows[2][0]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[2][0]);

  // Add priority 3 opaque window 0
  pbl_test_assert(NumModalPriorities > 3);
  window_stack_push(window_stacks[3], windows[3][0], false);

  // An opaque top window of a different stack is now obstructing the unfocusable top window
  // Top here throughout means that it is the top window of the window stack it is in
  // Test: An opaque top window above a unfocusable top window removes Unfocusable
  //       i.e. A unfocusable top window below an opaque top window does not result in Unfocusable
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(), ModalProperty_Exists |
                                                         ModalProperty_CompositorTransitions |
                                                         ModalProperty_RenderRequested);
  pbl_test_assert_eq(windows[3][0]->on_screen, true);
  pbl_test_assert_eq(windows[3][0]->is_click_configured, true);
  pbl_test_assert_eq(windows[2][1]->on_screen, false);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[3][0]);

  // Add priority 3 unfocusable window 1
  window_set_focusable(windows[3][1], false);
  window_stack_push(window_stacks[3], windows[3][1], false);

  // A unfocusable window is now the top window, and there is another unfocusable window below
  // Test: Multiple unfocusable top windows result in Unfocusable
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Exists | ModalProperty_CompositorTransitions |
                         ModalProperty_RenderRequested | ModalProperty_Unfocused);
  pbl_test_assert_eq(windows[3][1]->on_screen, true);
  pbl_test_assert_eq(windows[3][1]->is_click_configured, false);
  pbl_test_assert_eq(windows[3][0]->on_screen, false);
  pbl_test_assert_eq(windows[3][0]->is_click_configured, false);
  pbl_test_assert_eq(windows[2][1]->on_screen, false);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[3][0]);

  // Add priority 1 opaque window 0
  pbl_test_assert(NumModalPriorities > 1);
  window_stack_push(window_stacks[1], windows[1][0], false);

  // An opaque top window is now below two unfocusable top windows
  // Test: An opaque top window below a unfocusable top window removes Unfocusable
  //       i.e. A unfocusable top window above an opaque top window does not result in Unfocusable
  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(), ModalProperty_Exists |
                                                         ModalProperty_CompositorTransitions |
                                                         ModalProperty_RenderRequested);
  pbl_test_assert_eq(windows[3][1]->on_screen, true);
  pbl_test_assert_eq(windows[3][1]->is_click_configured, false);
  pbl_test_assert_eq(windows[2][1]->on_screen, false);
  pbl_test_assert_eq(windows[2][1]->is_click_configured, false);
  pbl_test_assert_eq(windows[1][0]->on_screen, false);
  pbl_test_assert_eq(windows[1][0]->is_click_configured, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, windows[1][0]);

  for (ModalPriority idx = ModalPriorityMin; idx < NumModalPriorities; idx++) {
    for (int i = 0; i < num_windows_per_stack; i++) {
      window_stack_remove(windows[idx][i], false);
      window_destroy(windows[idx][i]);
    }
  }
}

PBL_TEST(window_stack, modal_properties_enable_disable) {
  // Enable all modals
  modal_manager_set_min_priority(ModalPriorityMin);

  Window *window1 = window_create();
  modal_window_push(window1, ModalPriorityGeneric, false);

  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(), ModalProperty_Exists |
                                                         ModalProperty_CompositorTransitions |
                                                         ModalProperty_RenderRequested);

  // Disable all modals
  modal_manager_set_min_priority(ModalPriorityMax);

  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Transparent | ModalProperty_Unfocused);

  // Re-enable all modals
  modal_manager_set_min_priority(ModalPriorityMin);

  modal_manager_event_loop_upkeep();
  pbl_test_assert_eq(modal_manager_get_properties(),
                     ModalProperty_Exists | ModalProperty_CompositorTransitions);
}

// Description:
// This test ensures that when we push a window onto the modal window stack, then
// we push another window onto the modal window stack at a lower priority, then
// pushing the first at a lower priority than the second will bring the second onto
// the screen and subvert the first.
PBL_TEST(window_stack, modal_reprioritize) {
  Window *window1 = window_create();
  Window *window2 = window_create();
  uint8_t base_priority = ModalPriorityDiscreet + 3;

  window_set_click_config_provider(window1, prv_click_config_provider);

  window_set_click_config_provider(window2, prv_click_config_provider);

  modal_window_push(window1, base_priority, false);

  pbl_test_assert_eq(window1->on_screen, true);

  modal_window_push(window2, base_priority - 1, false);

  pbl_test_assert_eq(window1->on_screen, true);
  pbl_test_assert_eq(window2->on_screen, false);

  modal_window_push(window1, base_priority - 2, false);

  modal_manager_event_loop_upkeep();

  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window2->on_screen, true);

  window_stack_remove(window2, false);

  modal_manager_event_loop_upkeep();

  pbl_test_assert_eq(window2->on_screen, false);
  pbl_test_assert_eq(window1->on_screen, true);

  window_stack_remove(window1, true);

  pbl_test_assert_eq(window1->on_screen, false);

  window_destroy(window1);
  window_destroy(window2);
}

// Description:
// This test ensures that we are able to work with both the modal window stacks
// and the application stack at the same time.
PBL_TEST(window_stack, modal_and_app) {
  Window *window1 = window_create();
  Window *window2 = window_create();

  WindowStack *app_stack = app_state_get_window_stack();
  WindowStack *modal_stack = modal_manager_get_window_stack(ModalPriorityGeneric);

  pbl_test_check(app_stack);
  pbl_test_check(modal_stack);

  pbl_test_check(!app_stack->list_head);
  pbl_test_check(!modal_stack->list_head);

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  window_stack_push(app_stack, window1, true);

  pbl_test_assert_eq(window_stack_count(app_stack), 1);
  pbl_test_assert_eq(window1->on_screen, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, window1);

  // Switch to the kernel to push a modal window
  stub_pebble_tasks_set_current(PebbleTask_Main);

  window_stack_push(modal_stack, window2, true);

  pbl_test_assert_eq(window_stack_count(modal_stack), 1);
  pbl_test_assert_eq(window2->on_screen, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, window2);

  // Switch to modal happens via the compositor
  compositor_transition(nullptr);
  // Call the upkeep function so the change in state is handled
  modal_manager_event_loop_upkeep();

  // The app is now obstructed by an opaque modal, it should be idle
  pbl_test_assert(s_app_idle);

  // Assert that the window pushed onto the app stack has lost focus
  // We do this by checking the last event, which should have been a focus
  // lost event.
  PebbleEvent event = fake_event_get_last();
  pbl_test_assert_eq(event.type, PEBBLE_APP_WILL_CHANGE_FOCUS_EVENT);
  pbl_test_assert_eq(event.app_focus.in_focus, false);

  pbl_test_assert_eq(window_stack_count(app_stack), 1);

  // Pop the modal window off the stack
  window_stack_remove(window2, true);

  pbl_test_assert_eq(window_stack_count(modal_stack), 0);
  pbl_test_assert_eq(window2->on_screen, false);

  // Switch to app happens via the compositor
  compositor_transition(nullptr);
  // Call the upkeep function so the change in state is handled
  modal_manager_event_loop_upkeep();

  // The app is unobstructed, it should not be idle
  pbl_test_assert(!s_app_idle);

  // Assert that the window pushed onto the app stack has regained focus,
  // this is also done by checking the last event.
  event = fake_event_get_last();

  pbl_test_assert_eq(event.type, PEBBLE_APP_WILL_CHANGE_FOCUS_EVENT);
  pbl_test_assert_eq(event.app_focus.in_focus, true);

  pbl_test_assert_eq(window1->on_screen, true);

  window_stack_remove(window1, true);

  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window_stack_count(app_stack), 0);

  window_destroy(window1);
  window_destroy(window2);
}

// Tests modal and app transitions with a transparent modal window
PBL_TEST(window_stack, transparent_modal_and_app) {
  Window *window1 = window_create();
  Window *window2 = window_create();
  pbl_test_assert(!window_is_transparent(window2));
  window_set_transparent(window2, true);
  pbl_test_assert(window_is_transparent(window2));

  WindowStack *app_stack = app_state_get_window_stack();
  WindowStack *modal_stack = modal_manager_get_window_stack(ModalPriorityGeneric);

  pbl_test_check(app_stack);
  pbl_test_check(modal_stack);

  pbl_test_check(!app_stack->list_head);
  pbl_test_check(!modal_stack->list_head);

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  window_stack_push(app_stack, window1, true);

  pbl_test_assert_eq(window_stack_count(app_stack), 1);
  pbl_test_assert_eq(window1->on_screen, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, window1);

  // Switch to the kernel to push a modal window
  stub_pebble_tasks_set_current(PebbleTask_Main);

  window_stack_push(modal_stack, window2, true);

  pbl_test_assert_eq(window_stack_count(modal_stack), 1);
  pbl_test_assert_eq(window2->on_screen, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, window2);

  // Switch to modal happens via the compositor
  compositor_transition(nullptr);
  // Call the upkeep function so the change in state is handled
  modal_manager_event_loop_upkeep();

  // The app is now obstructed by a transparent modal, it should remain active
  pbl_test_assert(!s_app_idle);

  // Assert that the window pushed onto the app stack has lost focus
  // We do this by checking the last event, which should have been a focus
  // lost event.
  PebbleEvent event = fake_event_get_last();
  pbl_test_assert_eq(event.type, PEBBLE_APP_WILL_CHANGE_FOCUS_EVENT);
  pbl_test_assert_eq(event.app_focus.in_focus, false);

  pbl_test_assert_eq(window_stack_count(app_stack), 1);

  // Pop the modal window off the stack
  window_stack_remove(window2, true);

  pbl_test_assert_eq(window_stack_count(modal_stack), 0);
  pbl_test_assert_eq(window2->on_screen, false);

  // Switch to app happens via the compositor
  compositor_transition(nullptr);
  // Call the upkeep function so the change in state is handled
  modal_manager_event_loop_upkeep();

  // The app is unobstructed, it should remain active
  pbl_test_assert(!s_app_idle);

  // Assert that the window pushed onto the app stack has regained focus,
  // this is also done by checking the last event.
  event = fake_event_get_last();

  pbl_test_assert_eq(event.type, PEBBLE_APP_WILL_CHANGE_FOCUS_EVENT);
  pbl_test_assert_eq(event.app_focus.in_focus, true);

  pbl_test_assert_eq(window1->on_screen, true);

  window_stack_remove(window1, true);

  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window_stack_count(app_stack), 0);

  window_destroy(window1);
  window_destroy(window2);
}

// Tests modal and app transitions with an unfocusable modal window
PBL_TEST(window_stack, unfocusable_modal_and_app) {
  Window *window1 = window_create();
  Window *window2 = window_create();
  pbl_test_assert(window_is_focusable(window2));
  window_set_focusable(window2, false);
  pbl_test_assert(!window_is_focusable(window2));

  WindowStack *app_stack = app_state_get_window_stack();
  WindowStack *modal_stack = modal_manager_get_window_stack(ModalPriorityGeneric);

  pbl_test_check(app_stack);
  pbl_test_check(modal_stack);

  pbl_test_check(!app_stack->list_head);
  pbl_test_check(!modal_stack->list_head);

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  window_stack_push(app_stack, window1, true);

  pbl_test_assert_eq(window_stack_count(app_stack), 1);
  pbl_test_assert_eq(window1->on_screen, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, window1);

  // Switch to the kernel to push a modal window
  stub_pebble_tasks_set_current(PebbleTask_Main);

  window_stack_push(modal_stack, window2, true);

  pbl_test_assert_eq(window_stack_count(modal_stack), 1);
  pbl_test_assert_eq(window2->on_screen, true);
  pbl_test_assert_ptr_eq(s_last_click_configured_window, window1);

  // Switch to modal happens via the compositor
  compositor_transition(nullptr);
  // Call the upkeep function so the change in state is handled
  modal_manager_event_loop_upkeep();

  // The app is now obstructed by a unfocusable modal, it should remain active
  pbl_test_assert(!s_app_idle);

  // The app should retain focus
  PebbleEvent event = fake_event_get_last();
  pbl_test_assert_eq(event.type, PEBBLE_APP_WILL_CHANGE_FOCUS_EVENT);
  pbl_test_assert_eq(event.app_focus.in_focus, true);

  pbl_test_assert_eq(window_stack_count(app_stack), 1);

  // Pop the modal window off the stack
  window_stack_remove(window2, true);

  pbl_test_assert_eq(window_stack_count(modal_stack), 0);
  pbl_test_assert_eq(window2->on_screen, false);

  // Switch to app happens via the compositor
  compositor_transition(nullptr);
  // Call the upkeep function so the change in state is handled
  modal_manager_event_loop_upkeep();

  // The app is unobstructed, it should remain active
  pbl_test_assert(!s_app_idle);

  // Assert that the window pushed onto the app stack has remained focused
  event = fake_event_get_last();

  pbl_test_assert_eq(event.type, PEBBLE_APP_WILL_CHANGE_FOCUS_EVENT);
  pbl_test_assert_eq(event.app_focus.in_focus, true);

  pbl_test_assert_eq(window1->on_screen, true);

  window_stack_remove(window1, true);

  pbl_test_assert_eq(window1->on_screen, false);
  pbl_test_assert_eq(window_stack_count(app_stack), 0);

  window_destroy(window1);
  window_destroy(window2);
}

// Description:
// This test ensures that the flow of adding a window to the window stack is followed
// correctly.  That is, we add the window to the window stack, its load handler is
// called, it calls to set the click config, and the click config is set properly.
PBL_TEST(window_stack, window_flow) {
  Window *window = window_create();

  window_set_window_handlers(window, &(WindowHandlers){
                                       .load = prv_window_load,
                                       .unload = prv_window_unload,
                                       .appear = prv_window_appear,
                                       .disappear = prv_window_disappear
                                     });

  window_set_click_config_provider(window, prv_click_config_provider);

  pbl_test_check(window->is_waiting_for_click_config);

  WindowStack *stack = app_state_get_window_stack();

  pbl_test_check(stack);
  pbl_test_check(!stack->list_head);

  // Switch to the app state to push the window
  stub_pebble_tasks_set_current(PebbleTask_App);

  window_stack_push(stack, window, true);

  pbl_test_assert_eq(window->on_screen, 1);
  pbl_test_assert_eq(window_stack_count(stack), 1);

  // Ensure the load handler was called
  pbl_test_assert_eq(prv_get_load_unload_count(), 1);

  // Ensure the appear handler was called
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 1);

  // Ensure the click config handler was called
  pbl_test_assert_eq(window->is_waiting_for_click_config, false);

  window_stack_pop(stack, false);

  pbl_test_assert_eq(window_stack_count(stack), 0);

  // Ensure the disappear handler was called
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 0);

  // Ensure the unload handler was called
  pbl_test_assert_eq(prv_get_load_unload_count(), 0);
}

PBL_TEST(window_stack, dump) {
  WindowStack *stack = app_state_get_window_stack();
  Window *window1 = window_create();
  Window *window2 = window_create();
  Window *window3 = window_create();
  window1->debug_name = "Window1";
  window2->debug_name = "Window2";
  window3->debug_name = "Window3";

  window_stack_push(stack, window1, true);
  window_stack_push(stack, window2, true);
  window_stack_push(stack, window3, true);

  WindowStackDump *dump;
  size_t stack_depth = window_stack_dump(stack, &dump);
  pbl_test_assert_eq(stack_depth, 3);
  pbl_test_assert_ptr_eq(dump[0].addr, window3);
  pbl_test_assert_str_eq(dump[0].name, "Window3");
  pbl_test_assert_ptr_eq(dump[1].addr, window2);
  pbl_test_assert_str_eq(dump[1].name, "Window2");
  pbl_test_assert_ptr_eq(dump[2].addr, window1);
  pbl_test_assert_str_eq(dump[2].name, "Window1");
  pbl_free(dump);
}

PBL_TEST(window_stack, pop_all_modals) {
  Window *windows[NumModalPriorities];
  WindowStack *window_stacks[NumModalPriorities];

  for (ModalPriority idx = ModalPriorityMin; idx < NumModalPriorities; idx++) {
    window_stacks[idx] = modal_manager_get_window_stack(idx);
    windows[idx] = window_create();
    window_stack_push(window_stacks[idx], windows[idx], true);
    // Modals are visible as we push from lowest priority to top most
    pbl_test_assert(windows[idx]->on_screen);
  }

  // Only the top modal is visible
  modal_manager_event_loop_upkeep();
  for (ModalPriority idx = ModalPriorityMin; idx < NumModalPriorities; idx++) {
    pbl_test_assert_eq((bool)(windows[idx]->on_screen), (bool)((idx == NumModalPriorities - 1)));
  }

  // Pop all modals
  modal_manager_pop_all();
  modal_manager_event_loop_upkeep();

  static_assert(ModalPriorityMin == ModalPriorityDiscreet,
                "Update the test to handle priorities below discreet.");
  // Discreet should not be popped
  pbl_test_assert(windows[ModalPriorityDiscreet]->on_screen);

  // All other modals should be popped
  for (ModalPriority idx = ModalPriorityDiscreet + 1; idx < NumModalPriorities; idx++) {
    pbl_test_assert(!windows[idx]->on_screen);
  }
}

// Edge Case Tests
////////////////////////////////////

// Description:
// During the load handler of a window, we pop it.
PBL_TEST(window_stack, pop_during_window_load) {
  Window *window = window_create();
  window_set_window_handlers(
      window, &(WindowHandlers){.load = prv_pop_window_load, .unload = prv_window_unload});

  WindowStack *stack = app_state_get_window_stack();

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(stack);
  pbl_test_assert_eq(window_stack_count(stack), 0);

  window_stack_push(stack, window, true);

  pbl_test_assert_eq(window_stack_count(stack), 0);

  // We popped the window off the screen, but the unload handler
  // should not have been called for it, as it hasn't finished
  // unloading.
  pbl_test_assert_eq(prv_get_load_unload_count(), 1);
}

// Description:
// In this test, we push a window during the unload handler of a window.
PBL_TEST(window_stack, push_during_window_unload) {
  Window *window = window_create();

  window_set_window_handlers(
      window, &(WindowHandlers){.load = prv_window_load, .unload = prv_push_window_unload});

  WindowStack *stack = app_state_get_window_stack();

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(stack);
  pbl_test_assert_eq(window_stack_count(stack), 0);

  window_stack_push(stack, window, true);

  pbl_test_assert_eq(window_stack_count(stack), 1);
  pbl_test_assert_eq(window->on_screen, true);
  pbl_test_assert_eq(prv_get_load_unload_count(), 1);

  window_stack_pop(stack, true);

  pbl_test_assert_eq(window_stack_count(stack), 1);
  pbl_test_assert_eq(prv_get_load_unload_count(), 1);
}

// Description:
// In this test we push two windows that push windows during their unload handlers.
// We want to verify that those two windows stay on the stack after calling
// `window_stack_pop_all`.
PBL_TEST(window_stack, push_during_window_unload_multiple) {
  Window *window1 = window_create();
  Window *window2 = window_create();

  window_set_window_handlers(window1, &(WindowHandlers){
                                        .load = prv_window_load,
                                        .unload = prv_push_window_unload,
                                        .appear = prv_window_appear,
                                        .disappear = prv_window_disappear
                                      });

  window_set_window_handlers(window2, &(WindowHandlers){
                                        .load = prv_window_load,
                                        .unload = prv_push_window_unload,
                                        .appear = prv_window_appear,
                                        .disappear = prv_window_disappear
                                      });

  WindowStack *stack = app_state_get_window_stack();

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(stack);
  pbl_test_assert_eq(window_stack_count(stack), 0);

  window_stack_push(stack, window1, true);
  window_stack_push(stack, window2, true);

  pbl_test_assert_eq(window_stack_count(stack), 2);
  pbl_test_assert_eq(prv_get_load_unload_count(), 2);
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 1);

  window_stack_pop_all(stack, true);

  pbl_test_assert_eq(window_stack_count(stack), 2);
  pbl_test_assert_eq(prv_get_load_unload_count(), 2);
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 2);
  pbl_test_assert_eq(s_disappear_count, 2);
  pbl_test_assert_eq(s_appear_count, 4);

  window_stack_pop_all(stack, true);

  pbl_test_assert_eq(window_stack_count(stack), 0);
  pbl_test_assert_eq(prv_get_load_unload_count(), 0);
}

// Edge Case
// Description:
// During the unload handler of a window, we try to pop it.
PBL_TEST(window_stack, pop_during_window_unload) {
  Window *window = window_create();

  window_set_window_handlers(window, &(WindowHandlers){
                                       .load = prv_window_load,
                                       .unload = prv_pop_window_unload,
                                       .appear = prv_window_appear,
                                       .disappear = prv_window_disappear
                                     });

  WindowStack *stack = app_state_get_window_stack();

  // Switch to the app state to push a window
  stub_pebble_tasks_set_current(PebbleTask_App);

  pbl_test_check(stack);
  pbl_test_assert_eq(window_stack_count(stack), 0);

  window_stack_push(stack, window, true);

  pbl_test_assert(animation_is_scheduled(fake_animation_get_first_animation()));
  pbl_test_assert_eq(window_stack_count(stack), 1);
  pbl_test_assert_eq(prv_get_load_unload_count(), 1);
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 1);

  window_stack_remove(window, true);

  pbl_test_assert_eq(window_stack_count(stack), 0);
  pbl_test_assert_eq(prv_get_load_unload_count(), 0);
  pbl_test_assert_eq(prv_get_appear_disappear_count(), 0);
  // TODO: the transition stays scheduled after the window is unloaded
  //  pbl_test_assert(!(animation_is_scheduled(fake_animation_get_first_animation())));
}

// Push two windows back to back, before the first transition completes. This should cancel the
// first transition and instead run the second transition.
PBL_TEST(window_stack, double_animated_push) {
  Window *window1 = window_create();
  Window *window2 = window_create();

  WindowStack *stack = app_state_get_window_stack();

  window_stack_push(stack, window1, true);
  Animation *first = fake_animation_get_first_animation();

  pbl_test_assert(animation_is_scheduled(first));

  window_stack_push(stack, window2, true);
  Animation *second = fake_animation_get_next_animation(first);
  pbl_test_assert(!animation_is_scheduled(first));
  pbl_test_assert(animation_is_scheduled(second));
}
