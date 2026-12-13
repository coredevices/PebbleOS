/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Manager-level competition between the pan, swipe and tap recognizers registered together on a
// single layer. Verifies that a vertical drag starts the (vertical) pan while the swipe and tap
// fail, and that a fast horizontal flick completes the swipe while the pan and tap fail.

#include <stdint.h>

#include <pbl/kernel/time.h>

#include <pbl_test.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/recognizer/pan.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <pebble/graphics/ui/recognizer/recognizer_list.h>
#include <pebble/graphics/ui/recognizer/recognizer_manager.h>
#include <pebble/graphics/ui/recognizer/swipe.h>
#include <pebble/graphics/ui/recognizer/tap.h>
#include <pebble/graphics/ui/window.h>
#include <subsys/graphics/ui/recognizer/recognizer.h>
#include <subsys/graphics/ui/recognizer/recognizer_impl.h>

// Fakes
#include <fake_rtc.h>

// Stubs
#include "test_recognizer_impl.h"

#include <pbl/util/units.h>

static RecognizerList *s_app_list;
static Layer *s_active_layer;
static RecognizerManager *s_manager;

RecognizerList *app_state_get_recognizer_list(void) {
  return s_app_list;
}

RecognizerList *window_get_recognizer_list(Window *window) {
  if (!window) {
    return nullptr;
  }
  return layer_get_recognizer_list(&window->layer);
}

RecognizerManager *window_get_recognizer_manager(Window *window) {
  return s_manager;
}

struct Layer *window_get_root_layer(const Window *window) {
  if (!window) {
    return nullptr;
  }
  return &((Window *)window)->layer;
}

// The active layer is resolved by the manager on touchdown; short-circuit the geometry lookup.
Layer *layer_find_layer_containing_point(const Layer *node, const GPoint *point) {
  return s_active_layer;
}

// Recognizer identity, carried as the recognizer's user data so the shared event callback can tell
// which recognizer fired.
typedef enum RecId {
  RecId_Pan,
  RecId_Swipe,
  RecId_Tap,
  RecIdCount,
} RecId;

// Last event seen per recognizer, and the swipe direction captured at the instant the swipe
// completed. The manager resets recognizers once a gesture ends, so completion must be observed via
// the event callback (before the reset), not via post-liftoff state.
static RecognizerEvent s_last_event[RecIdCount];
static SwipeDirection s_completed_swipe_dir;

static void prv_sub_event_handler(const Recognizer *recognizer, RecognizerEvent event) {
  const RecId id = (RecId)(intptr_t)recognizer_get_user_data((Recognizer *)recognizer);
  s_last_event[id] = event;
  if ((id == RecId_Swipe) && (event == RecognizerEvent_Completed)) {
    s_completed_swipe_dir = swipe_recognizer_get_direction(recognizer);
  }
}

// setup and teardown
PBL_TEST_SETUP(recognizer_competition) {
  s_app_list = nullptr;
  s_active_layer = nullptr;
  s_manager = nullptr;
  for (int i = 0; i < RecIdCount; i++) {
    s_last_event[i] = -1;
  }
  s_completed_swipe_dir = SwipeDirection_None;
  fake_rtc_init(0, 0);
}

PBL_TEST_TEARDOWN(recognizer_competition) {
}

// Helpers
static void prv_dispatch(RecognizerManager *manager, TouchEventType type, int16_t x, int16_t y) {
  const TouchEvent e = {
    .type = type,
    .x = x,
    .y = y,
  };
  recognizer_manager_handle_touch_event(&e, manager);
}

static void prv_advance_ms(uint32_t ms) {
  fake_rtc_increment_ticks((uint64_t)ms * PBL_TICK_HZ / PBL_MSEC_PER_SEC);
}

typedef struct CompetitionScene {
  Window window;
  RecognizerList app_list;
  RecognizerManager manager;
  Layer layer;
  Recognizer *pan;
  Recognizer *swipe;
  Recognizer *tap;
} CompetitionScene;

// Build a scene with a vertical pan, a horizontal swipe and a tap all registered on one layer.
static void prv_scene_init(CompetitionScene *scene) {
  *scene = (CompetitionScene){};
  layer_init(&scene->window.layer, &GRectZero);
  layer_init(&scene->layer, &GRectZero);
  layer_add_child(&scene->window.layer, &scene->layer);

  s_app_list = &scene->app_list;
  s_manager = &scene->manager;
  recognizer_manager_init(&scene->manager);
  scene->manager.window = &scene->window;
  scene->manager.global_list = &scene->app_list;
  scene->manager.active_layer = &scene->layer;
  s_active_layer = &scene->layer;

  scene->pan =
      pan_recognizer_create(prv_sub_event_handler, (void *)(intptr_t)RecId_Pan, PanAxis_Vertical);
  scene->swipe = swipe_recognizer_create(prv_sub_event_handler, (void *)(intptr_t)RecId_Swipe,
                                         SwipeDirection_Left | SwipeDirection_Right);
  scene->tap = tap_recognizer_create(prv_sub_event_handler, (void *)(intptr_t)RecId_Tap);
  pbl_test_assert(scene->pan && scene->swipe && scene->tap);

  recognizer_add_to_list(scene->pan, &scene->layer.recognizer_list);
  recognizer_add_to_list(scene->swipe, &scene->layer.recognizer_list);
  recognizer_add_to_list(scene->tap, &scene->layer.recognizer_list);
}

static void prv_scene_deinit(CompetitionScene *scene) {
  recognizer_remove_from_list(scene->pan, &scene->layer.recognizer_list);
  recognizer_remove_from_list(scene->swipe, &scene->layer.recognizer_list);
  recognizer_remove_from_list(scene->tap, &scene->layer.recognizer_list);
  recognizer_destroy(scene->pan);
  recognizer_destroy(scene->swipe);
  recognizer_destroy(scene->tap);
}

// tests

// A slow, straight vertical drag: the vertical pan starts recognizing, and the manager fails the
// competing horizontal swipe and the tap.
PBL_TEST(recognizer_competition, vertical_drag_starts_pan) {
  CompetitionScene scene;
  prv_scene_init(&scene);

  prv_dispatch(&scene.manager, TouchEvent_Touchdown, 50, 50);
  prv_advance_ms(30);
  prv_dispatch(&scene.manager, TouchEvent_PositionUpdate, 50, 55); // 5px, nothing decides yet
  prv_advance_ms(30);
  prv_dispatch(&scene.manager, TouchEvent_PositionUpdate, 50, 70); // 20px down: pan starts

  pbl_test_assert_eq(recognizer_get_state(scene.pan), RecognizerState_Started);
  pbl_test_assert_eq(recognizer_get_state(scene.swipe), RecognizerState_Failed);
  pbl_test_assert_eq(recognizer_get_state(scene.tap), RecognizerState_Failed);

  prv_scene_deinit(&scene);
}

// A fast, straight horizontal flick: the swipe completes on liftoff, while the vertical pan and the
// tap both fail (the pan on the foreign axis, the tap on movement past its threshold).
PBL_TEST(recognizer_competition, fast_horizontal_completes_swipe) {
  CompetitionScene scene;
  prv_scene_init(&scene);

  prv_dispatch(&scene.manager, TouchEvent_Touchdown, 20, 80);
  prv_advance_ms(20);
  prv_dispatch(&scene.manager, TouchEvent_PositionUpdate, 50, 80);
  prv_advance_ms(20);
  prv_dispatch(&scene.manager, TouchEvent_PositionUpdate, 90, 80);
  // Pan and tap have already failed on the horizontal movement; the swipe is still tracking.
  pbl_test_assert_eq(recognizer_get_state(scene.pan), RecognizerState_Failed);
  pbl_test_assert_eq(recognizer_get_state(scene.tap), RecognizerState_Failed);

  prv_advance_ms(20);
  prv_dispatch(&scene.manager, TouchEvent_Liftoff, 0, 0);

  // The swipe completed (observed via its event, since the manager resets recognizers afterwards)
  // and its direction was captured as Right; neither pan nor tap ever completed.
  pbl_test_assert_eq(s_last_event[RecId_Swipe], RecognizerEvent_Completed);
  pbl_test_assert_eq(s_completed_swipe_dir, SwipeDirection_Right);
  pbl_test_assert(s_last_event[RecId_Pan] != RecognizerEvent_Completed);
  pbl_test_assert(s_last_event[RecId_Tap] != RecognizerEvent_Completed);

  prv_scene_deinit(&scene);
}
