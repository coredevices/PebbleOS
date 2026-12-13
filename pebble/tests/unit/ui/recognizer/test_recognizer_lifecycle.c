/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl_test.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <pebble/graphics/ui/recognizer/recognizer_manager.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_manager.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/shell/system_theme.h>
#include <subsys/graphics/ui/recognizer/recognizer.h>

// Stubs
#include <stubs_app_state.h>

bool modal_manager_is_window_visible(Window *window) {
  return false;
}
bool modal_manager_is_window_focused(Window *window) {
  return false;
}
bool layer_is_status_bar_layer(Layer *layer) {
  return false;
}

GDrawState graphics_context_get_drawing_state(GContext *ctx) {
  GDrawState state;
  memset(&state, 0, sizeof(GDrawState));
  return state;
}

void graphics_context_set_drawing_state(GContext *ctx, GDrawState draw_state) {
}

static RecognizerManager s_manager;
static RecognizerManager s_modal_manager;

RecognizerManager *app_state_get_recognizer_manager(void) {
  return &s_manager;
}

// The kernel (modal) recognizer manager twin. window_get_recognizer_manager routes non-app (modal)
// windows here.
RecognizerManager *modal_manager_get_recognizer_manager(void) {
  return &s_modal_manager;
}

PBL_TEST_SETUP(recognizer_lifecycle) {
  recognizer_manager_init(&s_manager);
}

PBL_TEST_TEARDOWN(recognizer_lifecycle) {
}

// window_get_recognizer_manager routing
////////////////////////////////////////

PBL_TEST(recognizer_lifecycle, get_manager_routing) {
  // NULL window -> NULL
  pbl_test_assert_ptr_eq(window_get_recognizer_manager(nullptr), nullptr);

  Window window = {};
  layer_init(&window.layer, &GRectZero);

  // Window with no parent stack -> NULL
  window.parent_window_stack = nullptr;
  pbl_test_assert_ptr_eq(window_get_recognizer_manager(&window), nullptr);

  // App window (parent stack is the app's window stack) -> the app manager
  window.parent_window_stack = app_state_get_window_stack();
  pbl_test_assert_ptr_eq(window_get_recognizer_manager(&window), &s_manager);

  // Modal window (parent stack is not the app's window stack) -> the kernel (modal) manager, kept
  // separate from the app manager so a focused modal's gestures never reach app recognizers.
  WindowStack modal_stack = {};
  window.parent_window_stack = &modal_stack;
  pbl_test_assert_ptr_eq(window_get_recognizer_manager(&window), &s_modal_manager);
}

// window_became_input_focus / window_lost_input_focus
////////////////////////////////////////

PBL_TEST(recognizer_lifecycle, became_and_lost_focus) {
  Window window = {};
  layer_init(&window.layer, &GRectZero);
  window.parent_window_stack = app_state_get_window_stack();

  // Another app window, used to check the wrong-window guard
  Window other = {};
  layer_init(&other.layer, &GRectZero);
  other.parent_window_stack = app_state_get_window_stack();

  // Put the manager into a non-idle state pointing at a stale window
  s_manager.window = &other;
  s_manager.state = RecognizerManagerState_RecognizersActive;
  s_manager.active_layer = &window.layer;

  // Becoming input focus cancels/resets and repoints the manager at this window
  window_became_input_focus(&window);
  pbl_test_assert_ptr_eq(s_manager.window, &window);
  pbl_test_assert_eq(s_manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(s_manager.active_layer, nullptr);

  // Losing focus on a window that is not the current one is a no-op
  s_manager.window = &window;
  window_lost_input_focus(&other);
  pbl_test_assert_ptr_eq(s_manager.window, &window);

  // Losing focus on the current window clears the window pointer
  window_lost_input_focus(&window);
  pbl_test_assert_ptr_eq(s_manager.window, nullptr);
}
