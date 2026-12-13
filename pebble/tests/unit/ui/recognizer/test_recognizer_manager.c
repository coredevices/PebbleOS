/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <pebble/graphics/ui/recognizer/recognizer_list.h>
#include <pebble/graphics/ui/recognizer/recognizer_manager.h>
#include <pebble/graphics/ui/window.h>
#include <subsys/graphics/ui/recognizer/recognizer.h>
#include <subsys/graphics/ui/recognizer/recognizer_impl.h>

// Stubs
#include "test_recognizer_impl.h"

static RecognizerList *s_app_list;
static Layer *s_active_layer;
static RecognizerManager *s_manager;
static TestImplData s_test_impl_data;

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

// Override find layer function so we don't have to muck around with points and layer bounds (also
// this process can change and this test will keep on working)
Layer *layer_find_layer_containing_point(const Layer *node, const GPoint *point) {
  return s_active_layer;
}

typedef struct RecognizerHandled {
  ListNode node;
  int idx;
} RecognizerHandled;

static ListNode *s_recognizers_handled;
static ListNode *s_recognizers_reset;

static bool prv_simultaneous_with_cb(const Recognizer *recognizer,
                                     const Recognizer *simultaneous_with) {
  return true;
}

static void prv_handle_touch_event(Recognizer *recognizer, const TouchEvent *touch_event) {
}

static bool prv_cancel(Recognizer *recognizer) {
  return false;
}

static void prv_reset(Recognizer *recognizer) {
}

static RecognizerImpl s_dummy_impl;

static void prv_clear_recognizers_processed(ListNode **list) {
  ListNode *node = *list;
  while (node) {
    ListNode *next = list_pop_head(node);
    free(node);
    node = next;
  }
  *list = nullptr;
}

static void prv_compare_recognizers_processed(int indices[], uint32_t count, ListNode **list) {
  printf(list == &s_recognizers_handled ? "Handle touch: " : "");
  printf(list == &s_recognizers_reset ? "Reset: " : "");
  printf("{ ");
  for (uint32_t i = 0; i < count; i++) {
    printf("%d, ", indices[i]);
  }
  printf("}");

  ListNode *node = *list;
  int list_num = list_count(node);
  bool failed = list_num != count;
  if (failed) {
    count = list_num;
  }

  if (!failed) {
    for (uint32_t i = 0; (i < count) && !failed; i++) {
      failed = (indices[i] != ((RecognizerHandled *)node)->idx);
      node = list_get_next(node);
    }
  }
  if (failed) {
    node = *list;
    printf(" != { ");
    for (uint32_t i = 0; i < count; i++) {
      printf("%d, ", ((RecognizerHandled *)node)->idx);
      node = list_get_next(node);
    }
    printf("}");
  }
  printf("\n");
  pbl_test_assert(!failed);

  prv_clear_recognizers_processed(list);
}

static void prv_sub_event_handler(const Recognizer *recognizer, RecognizerEvent event) {
}

// setup and teardown
PBL_TEST_SETUP(recognizer_manager) {
  s_test_impl_data = (TestImplData){};
  s_app_list = nullptr;
  s_active_layer = nullptr;
  s_manager = nullptr;
  s_dummy_impl = (RecognizerImpl){
    .handle_touch_event = prv_handle_touch_event,
    .cancel = prv_cancel,
    .reset = prv_reset,
  };
}

PBL_TEST_TEARDOWN(recognizer_manager) {
  prv_clear_recognizers_processed(&s_recognizers_handled);
  prv_clear_recognizers_processed(&s_recognizers_reset);
}

static void prv_store_recognizer_idx(Recognizer *recognizer, ListNode **list) {
  int *idx = recognizer_get_impl_data(recognizer, &s_dummy_impl);
  if (idx) {
    RecognizerHandled *rec = malloc(sizeof(RecognizerHandled));
    pbl_test_assert(rec);
    *rec = (RecognizerHandled){.idx = *idx};
    *list = list_get_head(list_append(*list, &rec->node));
  }
}

static bool prv_handle_dummy_touch_event(Recognizer *recognizer, void *unused) {
  prv_store_recognizer_idx(recognizer, &s_recognizers_handled);
  return true;
}

static Recognizer **prv_create_recognizers(int count) {
  Recognizer **recognizers = malloc(sizeof(Recognizer *) * count);
  pbl_test_assert(recognizers);
  for (int i = 0; i < count; i++) {
    recognizers[i] =
        recognizer_create_with_data(&s_dummy_impl, &i, sizeof(i), prv_sub_event_handler, nullptr);
    pbl_test_assert(recognizers[i]);
  }
  return recognizers;
}

static void prv_destroy_recognizers(Recognizer **recognizers, int count) {
  for (int i = 0; i < count; i++) {
    recognizer_destroy(recognizers[i]);
  }
  free(recognizers);
}
// tests

bool prv_process_all_recognizers(RecognizerManager *manager, RecognizerListIteratorCb iter_cb,
                                 void *context);

PBL_TEST(recognizer_manager, process_all_recognizers) {
  const int k_rec_count = 7;
  Recognizer **recognizers = prv_create_recognizers(k_rec_count);
  RecognizerManager manager;
  recognizer_manager_init(&manager);

  // ensure this runs without crashing even if there are no recognizer lists
  prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr);

  RecognizerList app_list = {};
  s_app_list = &app_list;
  Window window = {};
  layer_init(&window.layer, &GRectZero);
  manager.window = &window;
  manager.global_list = &app_list;

  Layer layer_a, layer_b, layer_c;
  layer_init(&layer_a, &GRectZero);
  layer_init(&layer_b, &GRectZero);
  layer_init(&layer_c, &GRectZero);
  layer_add_child(&window.layer, &layer_a);
  layer_add_child(&layer_a, &layer_b);
  layer_add_child(&window.layer, &layer_c);
  manager.active_layer = &layer_c;

  // ensure that this runs without crashing even if all the lists are empty
  prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr);

  // One recognizer attached to the active layer
  recognizer_add_to_list(recognizers[0], &layer_c.recognizer_list);
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){0}, 1, &s_recognizers_handled);

  // Two recognizers attached to the active layer - processed in order that they were added
  recognizer_add_to_list(recognizers[1], &layer_c.recognizer_list);
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){0, 1}, 2, &s_recognizers_handled);

  // Recognizers that attached to layers other than the active layer and its ancestors will not be
  // processed
  recognizer_add_to_list(recognizers[2], &layer_a.recognizer_list);
  recognizer_add_to_list(recognizers[3], &layer_a.recognizer_list);
  recognizer_add_to_list(recognizers[4], &layer_b.recognizer_list);
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){0, 1}, 2, &s_recognizers_handled);

  // Recognizers attached to children of active layer will not be evaluated
  manager.active_layer = &layer_a;
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){2, 3}, 2, &s_recognizers_handled);

  // Recognizers attached to active layer will be processed before those attached to their ancestors
  manager.active_layer = &layer_b;
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){4, 2, 3}, 3, &s_recognizers_handled);

  // Recognizers attached to window processed before layer recognizers
  recognizer_add_to_list(recognizers[5], window_get_recognizer_list(&window));
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){5, 4, 2, 3}, 4, &s_recognizers_handled);

  // Recognizers attached to app processed before window and layer recognizers
  recognizer_add_to_list(recognizers[6], &app_list);
  pbl_test_assert(prv_process_all_recognizers(&manager, prv_handle_dummy_touch_event, nullptr));
  prv_compare_recognizers_processed((int[]){6, 5, 4, 2, 3}, 5, &s_recognizers_handled);

  prv_destroy_recognizers(recognizers, k_rec_count);
}

bool prv_dispatch_touch_event(Recognizer *recognizer, void *context);

PBL_TEST(recognizer_manager, dispatch_touch_event) {
  bool handled = false;
  s_test_impl_data.handled = &handled;
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);

  // Copied from recognizer_manager.c
  TouchEvent t;
  struct ProcessTouchCtx {
    Recognizer *triggered;
    const TouchEvent *touch_event;
  } ctx = {.triggered = nullptr, .touch_event = &t};

  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(handled);
  pbl_test_assert(!ctx.triggered);

  handled = false;
  // Recognizer should not get a touch event when it is in inactive states
  r->state = RecognizerState_Failed;
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(!handled);
  pbl_test_assert(!ctx.triggered);

  r->state = RecognizerState_Cancelled;
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(!handled);
  pbl_test_assert(!ctx.triggered);

  r->state = RecognizerState_Completed;
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(!handled);
  pbl_test_assert(!ctx.triggered);

  r->state = RecognizerState_Started;
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(handled);
  pbl_test_assert_ptr_eq(ctx.triggered, r);
  ctx.triggered = nullptr;
  handled = false;

  r->state = RecognizerState_Updated;
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(handled);
  pbl_test_assert_ptr_eq(ctx.triggered, r);
  handled = false;
  ctx.triggered = nullptr;

  NEW_RECOGNIZER(s) = test_recognizer_create(&s_test_impl_data, nullptr);
  s->state = RecognizerState_Started;
  r->state = RecognizerState_Possible;
  ctx.triggered = s;
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(!handled);

  recognizer_set_simultaneous_with(r, prv_simultaneous_with_cb);
  pbl_test_assert(prv_dispatch_touch_event(r, &ctx));
  pbl_test_assert(handled);
  pbl_test_assert_ptr_eq(ctx.triggered, s);
}

bool prv_fail_recognizer(Recognizer *recognizer, void *context);

PBL_TEST(recognizer_manager, fail_recognizer) {
  NEW_RECOGNIZER(r1) = test_recognizer_create(&s_test_impl_data, nullptr);
  NEW_RECOGNIZER(r2) = test_recognizer_create(&s_test_impl_data, nullptr);
  r2->state = RecognizerState_Started;

  // copied from recognizer_manager.c
  struct FailRecognizerCtx {
    Recognizer *triggered;
    bool recognizers_active;
  } ctx = {.triggered = r2, .recognizers_active = false};

  pbl_test_assert(prv_fail_recognizer(r2, &ctx));
  pbl_test_assert_eq(r2->state, RecognizerState_Started);
  pbl_test_assert(!ctx.recognizers_active);

  ctx.recognizers_active = false;
  r1->state = RecognizerState_Possible;
  pbl_test_assert(prv_fail_recognizer(r1, &ctx));
  pbl_test_assert_eq(r1->state, RecognizerState_Failed);
  pbl_test_assert(!ctx.recognizers_active);

  // Make sure that we don't try to fail a recognizer twice (causing an assert)
  pbl_test_assert(prv_fail_recognizer(r1, &ctx));
  pbl_test_assert_eq(r1->state, RecognizerState_Failed);

  r1->state = RecognizerState_Possible;
  recognizer_set_simultaneous_with(r1, prv_simultaneous_with_cb);
  pbl_test_assert(prv_fail_recognizer(r1, &ctx));
  pbl_test_assert_eq(r1->state, RecognizerState_Possible);
  pbl_test_assert(ctx.recognizers_active);
}

static RecognizerState s_next_state = RecognizerStateCount;
static int s_idx_to_change = -1;
static void prv_handle_touch_event_test(Recognizer *recognizer, const TouchEvent *touch_event) {
  int *idx = recognizer_get_impl_data(recognizer, &s_dummy_impl);
  prv_store_recognizer_idx(recognizer, &s_recognizers_handled);
  if ((s_idx_to_change >= 0) && (*idx == s_idx_to_change)) {
    recognizer_transition_state(recognizer, s_next_state);
    s_idx_to_change = -1;
    s_next_state = RecognizerStateCount;
  }
}

static void prv_reset_test(Recognizer *recognizer) {
  prv_store_recognizer_idx(recognizer, &s_recognizers_reset);
}

PBL_TEST(recognizer_manager, handle_touch_event) {
  const int k_rec_count = 5;
  s_dummy_impl.handle_touch_event = prv_handle_touch_event_test;
  s_dummy_impl.reset = prv_reset_test;
  Recognizer **recognizers = prv_create_recognizers(k_rec_count);

  RecognizerList app_list = {};
  s_app_list = &app_list;

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  Layer *root = &window.layer;
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  manager.window = &window;
  manager.global_list = &app_list;

  Layer layer_a, layer_b, layer_c;
  layer_init(&layer_a, &GRectZero);
  layer_init(&layer_b, &GRectZero);
  layer_init(&layer_c, &GRectZero);
  layer_add_child(root, &layer_a);
  layer_add_child(root, &layer_b);
  layer_add_child(&layer_a, &layer_c);

  recognizer_add_to_list(recognizers[0], window_get_recognizer_list(&window));
  recognizer_add_to_list(recognizers[1], &layer_a.recognizer_list);
  recognizer_add_to_list(recognizers[2], &layer_b.recognizer_list);
  recognizer_add_to_list(recognizers[3], &layer_c.recognizer_list);
  recognizer_add_to_list(recognizers[4], s_app_list);

  s_active_layer = &layer_c;
  TouchEvent e = {.type = TouchEvent_PositionUpdate};

  // No active recognizers because manager is waiting for a touchdown event
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_handled);

  // Touchdown event occurs, active layer is found and all applicable recognizers receive events
  // while none have started recognizing
  e.type = TouchEvent_Touchdown;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Possible);

  // All recognizers receive events while none have started recognizing
  e.type = TouchEvent_PositionUpdate;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Possible);

  // Same as above. Different event type
  e.type = TouchEvent_Liftoff;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Possible);

  // A recognizer's gesture starts to be recognized. All other recognizers failed. A Touchdown
  // while not idle would self-reset, so a mid-gesture event drives the trigger.
  e.type = TouchEvent_PositionUpdate;
  s_next_state = RecognizerState_Started;
  s_idx_to_change = 3;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3}, 3, &s_recognizers_handled);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Failed);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Failed);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Started);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Failed);

  // Only layer A recognizer's gesture receives touch events
  e.type = TouchEvent_PositionUpdate;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){3}, 1, &s_recognizers_handled);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Failed);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Failed);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Started);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Failed);

  // Layer A recognizer's gesture updates. Only that recognizer receives touch events
  e.type = TouchEvent_Liftoff;
  s_next_state = RecognizerState_Updated;
  s_idx_to_change = 3;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){3}, 1, &s_recognizers_handled);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Updated);

  // Layer A recognizer's gesture completes and all recognizers are reset
  e.type = TouchEvent_Liftoff;
  s_next_state = RecognizerState_Completed;
  s_idx_to_change = 3;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){3}, 1, &s_recognizers_handled);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_reset);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[2]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Possible);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Possible);

  // Layer A recognizer's gesture does not complete because there is no active layer until a
  // touchdown occurs
  e.type = TouchEvent_PositionUpdate;
  s_next_state = RecognizerState_Completed;
  s_idx_to_change = 3;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_handled);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);

  // Layer A's recognizer's gesture completes immediately. All recognizers receive the touch event
  // because Layer A's recognizers receive the touch events last. All recognizers in the chain are
  // reset
  e.type = TouchEvent_Touchdown;
  s_next_state = RecognizerState_Completed;
  s_idx_to_change = 1;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_reset);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);

  // The app's recognizer's gesture completes immediately. Only the app's recognizer sees the touch
  // events. All recognizers in the chain are reset
  e.type = TouchEvent_Touchdown;
  s_next_state = RecognizerState_Completed;
  s_idx_to_change = 4;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4}, 1, &s_recognizers_handled);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_reset);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);

  // Layer C recognizer starts recognizing a gesture, failing other recognizers
  e.type = TouchEvent_Touchdown;
  s_next_state = RecognizerState_Started;
  s_idx_to_change = 1;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Failed);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Started);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Failed);
  pbl_test_assert_eq(recognizers[4]->state, RecognizerState_Failed);

  // NOTE: A second Touchdown while a gesture is in progress self-resets the manager (see the
  // dedicated self-reset test). Multitouch layer-change handling has been removed.

  prv_destroy_recognizers(recognizers, k_rec_count);
}

PBL_TEST(recognizer_manager, cancel_and_reset) {
  const int k_rec_count = 1;
  Recognizer **recognizers = prv_create_recognizers(k_rec_count);

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  manager.window = &window;

  Layer layer_a;
  layer_init(&layer_a, &GRectZero);
  layer_add_child(&window.layer, &layer_a);
  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersTriggered;

  recognizer_add_to_list(recognizers[0], &layer_a.recognizer_list);
  recognizers[0]->state = RecognizerState_Started;
  manager.triggered = recognizers[0];

  recognizer_manager_cancel_and_reset(&manager);

  // State, active layer and triggered are cleared and recognizers reset, but the window is
  // untouched
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  pbl_test_assert_ptr_eq(manager.triggered, nullptr);
  pbl_test_assert_ptr_eq(manager.window, &window);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Possible);

  prv_destroy_recognizers(recognizers, k_rec_count);
}

PBL_TEST(recognizer_manager, self_reset) {
  const int k_rec_count = 5;
  s_dummy_impl.handle_touch_event = prv_handle_touch_event_test;
  s_dummy_impl.reset = prv_reset_test;
  Recognizer **recognizers = prv_create_recognizers(k_rec_count);

  RecognizerList app_list = {};
  s_app_list = &app_list;

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  Layer *root = &window.layer;
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  manager.window = &window;
  manager.global_list = &app_list;

  Layer layer_a, layer_c;
  layer_init(&layer_a, &GRectZero);
  layer_init(&layer_c, &GRectZero);
  layer_add_child(root, &layer_a);
  layer_add_child(&layer_a, &layer_c);

  recognizer_add_to_list(recognizers[0], window_get_recognizer_list(&window));
  recognizer_add_to_list(recognizers[1], &layer_a.recognizer_list);
  recognizer_add_to_list(recognizers[3], &layer_c.recognizer_list);
  recognizer_add_to_list(recognizers[4], s_app_list);

  s_active_layer = &layer_c;
  TouchEvent e = {.type = TouchEvent_Touchdown};

  // First Touchdown from idle: the deep layer_c recognizer (idx 3) triggers a gesture
  s_next_state = RecognizerState_Started;
  s_idx_to_change = 3;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3}, 3, &s_recognizers_handled);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_ptr_eq(manager.triggered, recognizers[3]);

  // A Touchdown while not idle self-resets, then starts fresh. The deep layer_c recognizer receives
  // this same Touchdown, so it appears in the handled list again.
  e.type = TouchEvent_Touchdown;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);
  pbl_test_assert_ptr_eq(manager.triggered, nullptr);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Possible);
  // Clear the reset bookkeeping accumulated by the self-reset before the next step
  prv_clear_recognizers_processed(&s_recognizers_reset);

  // Trigger a gesture again so the manager is non-idle for the next step
  e.type = TouchEvent_PositionUpdate;
  s_next_state = RecognizerState_Started;
  s_idx_to_change = 3;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_clear_recognizers_processed(&s_recognizers_handled);
  prv_clear_recognizers_processed(&s_recognizers_reset);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);

  // A non_navigational Touchdown self-resets and then stays idle: no recognizer sees the event
  e.type = TouchEvent_Touchdown;
  e.non_navigational = true;
  recognizer_manager_handle_touch_event(&e, &manager);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_handled);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(manager.triggered, nullptr);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  pbl_test_assert_eq(recognizers[3]->state, RecognizerState_Possible);

  // A navigational Touchdown from idle proceeds normally
  e.non_navigational = false;
  s_next_state = RecognizerStateCount;
  s_idx_to_change = -1;
  recognizer_manager_handle_touch_event(&e, &manager);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);

  prv_destroy_recognizers(recognizers, k_rec_count);
}

PBL_TEST(recognizer_manager, self_reset_different_layer) {
  const int k_rec_count = 5;
  s_dummy_impl.handle_touch_event = prv_handle_touch_event_test;
  s_dummy_impl.reset = prv_reset_test;
  Recognizer **recognizers = prv_create_recognizers(k_rec_count);

  RecognizerList app_list = {};
  s_app_list = &app_list;

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  Layer *root = &window.layer;
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  manager.window = &window;
  manager.global_list = &app_list;

  // Two disjoint subtrees hanging off the root:
  //   root -> layer_a -> layer_c   (subtree the first gesture activates)
  //   root -> layer_b              (different subtree the mid-gesture Touchdown lands on)
  Layer layer_a, layer_b, layer_c;
  layer_init(&layer_a, &GRectZero);
  layer_init(&layer_b, &GRectZero);
  layer_init(&layer_c, &GRectZero);
  layer_add_child(root, &layer_a);
  layer_add_child(&layer_a, &layer_c);
  layer_add_child(root, &layer_b);

  recognizer_add_to_list(recognizers[0], window_get_recognizer_list(&window));
  recognizer_add_to_list(recognizers[1], &layer_a.recognizer_list);
  recognizer_add_to_list(recognizers[2], &layer_b.recognizer_list);
  recognizer_add_to_list(recognizers[3], &layer_c.recognizer_list);
  recognizer_add_to_list(recognizers[4], s_app_list);

  // No recognizer should trigger a gesture on its own during this test
  s_next_state = RecognizerStateCount;
  s_idx_to_change = -1;

  // First Touchdown from idle activates the layer_c subtree
  s_active_layer = &layer_c;
  TouchEvent e = {.type = TouchEvent_Touchdown};
  recognizer_manager_handle_touch_event(&e, &manager);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_c);
  // The layer_c chain (app, window, layer_c, layer_a) all saw the Touchdown
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1}, 4, &s_recognizers_handled);
  // layer_b is in a different subtree, so its recognizer never saw the event
  pbl_test_assert_eq(recognizers[2]->state, RecognizerState_Possible);
  // Drop the reset bookkeeping so far so the next step's reset list is isolated
  prv_clear_recognizers_processed(&s_recognizers_reset);

  // A navigational mid-gesture Touchdown now lands on the DIFFERENT layer_b subtree
  s_active_layer = &layer_b;
  e.type = TouchEvent_Touchdown;
  e.non_navigational = false;
  recognizer_manager_handle_touch_event(&e, &manager);

  // The manager switched its active layer to the new subtree (pins active_layer = new_active_layer)
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_b);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);

  // prv_reset reset the whole OLD chain (app, window, layer_c, layer_a); the self-reset else-fork
  // then additionally resets the NEW layer_b subtree, so layer_b's recognizer (idx 2) is appended
  // to the reset list. Neutralizing that reset drops idx 2 here.
  prv_compare_recognizers_processed((int[]){4, 0, 3, 1, 2}, 5, &s_recognizers_reset);

  // Only the new active chain (app, window, layer_b) is dispatched the Touchdown; the old layer_c
  // subtree recognizers (idx 3, 1) are not
  prv_compare_recognizers_processed((int[]){4, 0, 2}, 3, &s_recognizers_handled);

  // The new layer's recognizer was reset to Possible so it takes part in the new gesture
  pbl_test_assert_eq(recognizers[2]->state, RecognizerState_Possible);

  prv_destroy_recognizers(recognizers, k_rec_count);
}

PBL_TEST(recognizer_manager, orphan_reregistration) {
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);

  RecognizerManager manager;
  recognizer_manager_init(&manager);
  Window window = {};
  layer_init(&window.layer, &GRectZero);
  window.layer.window = &window;
  manager.window = &window;

  Layer layer_a;
  layer_init(&layer_a, &GRectZero);

  // Attach the recognizer while the layer has no window: the manager is NULL so it is not
  // registered
  s_manager = nullptr;
  layer_attach_recognizer(&layer_a, r);
  pbl_test_assert_ptr_eq(recognizer_get_manager(r), nullptr);

  // Adding the layer to the window re-registers the orphaned recognizer via layer_set_window
  s_manager = &manager;
  layer_add_child(&window.layer, &layer_a);
  pbl_test_assert_ptr_eq(recognizer_get_manager(r), &manager);
}

PBL_TEST(recognizer_manager, deregister_recognizer) {
  NEW_RECOGNIZER(r1) = test_recognizer_create(&s_test_impl_data, nullptr);
  NEW_RECOGNIZER(r2) = test_recognizer_create(&s_test_impl_data, nullptr);

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  Layer *root = &window.layer;
  RecognizerManager manager;
  recognizer_manager_init(&manager);

  Layer layer_a;
  layer_init(&layer_a, &GRectZero);
  layer_add_child(root, &layer_a);

  manager.window = &window;
  manager.active_layer = &layer_a;

  recognizer_add_to_list(r1, &layer_a.recognizer_list);
  recognizer_add_to_list(r2, &layer_a.recognizer_list);

  RecognizerManager manager2;
  recognizer_set_manager(r1, &manager2);

  recognizer_manager_deregister_recognizer(&manager, r1);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  pbl_test_assert_ptr_eq(recognizer_get_manager(r1), &manager2);

  recognizer_set_manager(r1, &manager);

  recognizer_manager_deregister_recognizer(&manager, r1);
  pbl_test_assert(!recognizer_get_manager(r1));
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);

  recognizer_set_manager(r1, &manager);
  r1->state = RecognizerState_Started;
  r2->state = RecognizerState_Failed;
  manager.triggered = r1;
  manager.state = RecognizerManagerState_RecognizersTriggered;
  recognizer_manager_deregister_recognizer(&manager, r1);
  pbl_test_assert(!manager.triggered);
  pbl_test_assert(!manager.active_layer);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_eq(r2->state, RecognizerState_Possible);
  pbl_test_assert(!recognizer_get_manager(r1));

  recognizer_set_manager(r1, &manager);
  r1->state = RecognizerState_Possible;
  r2->state = RecognizerState_Started;
  manager.active_layer = &layer_a;
  manager.triggered = r2;
  manager.state = RecognizerManagerState_RecognizersTriggered;
  recognizer_manager_deregister_recognizer(&manager, r1);
  pbl_test_assert_ptr_eq(manager.triggered, r2);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_eq(r2->state, RecognizerState_Started);
  pbl_test_assert(!recognizer_get_manager(r1));

  recognizer_set_manager(r1, &manager);
  recognizer_set_simultaneous_with(r2, prv_simultaneous_with_cb);
  r1->state = RecognizerState_Started;
  r2->state = RecognizerState_Started;
  manager.triggered = r1;
  manager.state = RecognizerManagerState_RecognizersTriggered;
  recognizer_manager_deregister_recognizer(&manager, r1);
  pbl_test_assert_ptr_eq(manager.triggered, r2);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_eq(r2->state, RecognizerState_Started);
  pbl_test_assert(!recognizer_get_manager(r1));
}

PBL_TEST(recognizer_manager, null_manager_register) {
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);
  recognizer_set_manager(r, nullptr);

  // A NULL manager is a soft no-op (layer attached before it is added to a window)
  recognizer_manager_register_recognizer(nullptr, r);
  recognizer_manager_deregister_recognizer(nullptr, r);
  pbl_test_assert_ptr_eq(recognizer_get_manager(r), nullptr);

  // The assert on the recognizer argument is preserved
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  pbl_test_assert_panic(recognizer_manager_register_recognizer(&manager, nullptr));
  pbl_test_assert_panic(recognizer_manager_deregister_recognizer(&manager, nullptr));
}

PBL_TEST(recognizer_manager, null_manager_state_change) {
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);

  // Must not crash with a NULL manager or a NULL changed recognizer
  recognizer_manager_handle_state_change(nullptr, r);
  recognizer_manager_handle_state_change(nullptr, nullptr);

  RecognizerManager manager;
  recognizer_manager_init(&manager);
  recognizer_manager_handle_state_change(&manager, nullptr);
}

PBL_TEST(recognizer_manager, cancel_touches) {
  const int k_rec_count = 2;
  Recognizer **recognizers = prv_create_recognizers(k_rec_count);

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  manager.window = &window;

  Layer layer_a;
  layer_init(&layer_a, &GRectZero);
  layer_add_child(&window.layer, &layer_a);
  manager.active_layer = &layer_a;

  recognizer_add_to_list(recognizers[0], &layer_a.recognizer_list);
  recognizer_add_to_list(recognizers[1], &layer_a.recognizer_list);
  recognizers[0]->state = RecognizerState_Started;
  recognizers[1]->state = RecognizerState_Possible;

  // Must not crash even though the cancel path dispatches with a NULL context
  recognizer_manager_cancel_touches(&manager);
  pbl_test_assert_eq(recognizers[0]->state, RecognizerState_Cancelled);
  pbl_test_assert_eq(recognizers[1]->state, RecognizerState_Failed);

  prv_destroy_recognizers(recognizers, k_rec_count);
}

PBL_TEST(recognizer_manager, handle_state_change) {
  const int k_rec_count = 2;
  s_dummy_impl.handle_touch_event = prv_handle_touch_event_test;
  s_dummy_impl.reset = prv_reset_test;
  Recognizer **r = prv_create_recognizers(k_rec_count);

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  Layer *root = &window.layer;
  RecognizerManager manager;
  recognizer_manager_init(&manager);

  Layer layer_a;
  layer_init(&layer_a, &GRectZero);
  layer_add_child(root, &layer_a);

  manager.window = &window;
  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersActive;

  recognizer_add_to_list(r[0], &layer_a.recognizer_list);
  recognizer_add_to_list(r[1], &layer_a.recognizer_list);

  recognizer_set_manager(r[0], &manager);
  recognizer_set_manager(r[1], &manager);

  r[0]->state = RecognizerState_Failed;
  recognizer_manager_handle_state_change(&manager, r[0]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);

  r[1]->state = RecognizerState_Failed;
  recognizer_manager_handle_state_change(&manager, r[1]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  prv_compare_recognizers_processed((int[]){0, 1}, 2, &s_recognizers_reset);

  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersActive;
  manager.triggered = nullptr;
  r[0]->state = RecognizerState_Started;
  r[1]->state = RecognizerState_Possible;
  recognizer_manager_handle_state_change(&manager, r[0]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_ptr_eq(manager.triggered, r[0]);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);
  pbl_test_assert_eq(r[0]->state, RecognizerState_Started);
  pbl_test_assert_eq(r[1]->state, RecognizerState_Failed);

  r[0]->state = RecognizerState_Updated;
  recognizer_manager_handle_state_change(&manager, r[0]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_ptr_eq(manager.triggered, r[0]);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);

  r[0]->state = RecognizerState_Completed;
  recognizer_manager_handle_state_change(&manager, r[0]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(manager.triggered, nullptr);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  prv_compare_recognizers_processed((int[]){0, 1}, 2, &s_recognizers_reset);
  pbl_test_assert_eq(r[0]->state, RecognizerState_Possible);
  pbl_test_assert_eq(r[1]->state, RecognizerState_Possible);

  r[0]->state = RecognizerState_Completed;
  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersActive;
  manager.triggered = nullptr;
  recognizer_manager_handle_state_change(&manager, r[0]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(manager.triggered, nullptr);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  prv_compare_recognizers_processed((int[]){0, 1}, 2, &s_recognizers_reset);
  pbl_test_assert_eq(r[0]->state, RecognizerState_Possible);
  pbl_test_assert_eq(r[1]->state, RecognizerState_Possible);

  r[0]->state = RecognizerState_Cancelled;
  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersActive;
  manager.triggered = r[0];
  recognizer_manager_handle_state_change(&manager, r[0]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);
  pbl_test_assert_ptr_eq(manager.triggered, nullptr);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  prv_compare_recognizers_processed((int[]){0, 1}, 2, &s_recognizers_reset);

  recognizer_set_simultaneous_with(r[0], prv_simultaneous_with_cb);
  r[0]->state = RecognizerState_Started;
  r[1]->state = RecognizerState_Completed;
  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersTriggered;
  manager.triggered = r[0];
  recognizer_manager_handle_state_change(&manager, r[1]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_ptr_eq(manager.triggered, r[0]);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);
  pbl_test_assert_eq(r[0]->state, RecognizerState_Started);
  pbl_test_assert_eq(r[1]->state, RecognizerState_Completed);

  recognizer_set_simultaneous_with(r[0], prv_simultaneous_with_cb);
  r[0]->state = RecognizerState_Started;
  r[1]->state = RecognizerState_Completed;
  manager.active_layer = &layer_a;
  manager.state = RecognizerManagerState_RecognizersTriggered;
  manager.triggered = r[1];
  recognizer_manager_handle_state_change(&manager, r[1]);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersTriggered);
  pbl_test_assert_ptr_eq(manager.triggered, r[0]);
  pbl_test_assert_ptr_eq(manager.active_layer, &layer_a);
  prv_compare_recognizers_processed(nullptr, 0, &s_recognizers_reset);
  pbl_test_assert_eq(r[0]->state, RecognizerState_Started);
  pbl_test_assert_eq(r[1]->state, RecognizerState_Completed);
}

PBL_TEST(recognizer_manager, layer_deinit_invalidates_active_layer) {
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  s_manager = &manager; // returned by this file's window_get_recognizer_manager stub

  Window window = {};
  layer_init(&window.layer, &GRectZero);
  window.layer.window = &window; // window_init() does this in production
  manager.window = &window;

  Layer parent, child;
  layer_init(&parent, &GRectZero);
  layer_init(&child, &GRectZero);
  layer_add_child(&window.layer, &parent);
  layer_add_child(&parent, &child);

  // A gesture is in flight on `child`. Destroying an ANCESTOR of the active layer mid-gesture
  // must reset the manager: the per-event walk over active_layer's parent chain would otherwise
  // dereference the freed layer.
  manager.state = RecognizerManagerState_RecognizersActive;
  manager.active_layer = &child;
  layer_deinit(&parent);
  pbl_test_assert_ptr_eq(manager.active_layer, nullptr);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_WaitForTouchdown);

  // A layer unrelated to the active chain must NOT disturb an in-flight gesture.
  Layer other, active;
  layer_init(&other, &GRectZero);
  layer_init(&active, &GRectZero);
  layer_add_child(&window.layer, &other);
  layer_add_child(&window.layer, &active);
  manager.state = RecognizerManagerState_RecognizersActive;
  manager.active_layer = &active;
  layer_deinit(&other);
  pbl_test_assert_ptr_eq(manager.active_layer, &active);
  pbl_test_assert_eq(manager.state, RecognizerManagerState_RecognizersActive);

  s_manager = nullptr;
}

PBL_TEST(recognizer_manager, completed_trigger_spares_simultaneous) {
  RecognizerManager manager;
  recognizer_manager_init(&manager);
  RecognizerList list = {};
  manager.global_list = &list;
  manager.window = nullptr; // stubs return NULL lists/root for a NULL window

  // T completes on the Touchdown itself (tap-like), so the trigger is already inactive during the
  // fail-others pass of the same event.
  RecognizerState t_state = RecognizerState_Completed;
  bool t_updated = false;
  TestImplData t_data = {.new_state = &t_state, .updated = &t_updated};
  TestImplData plain_data = {};

  // List order is the essence: the simultaneous r1 is examined BEFORE r2, whose failure in the
  // same pass must not overwrite the fact that r1 is still active.
  NEW_RECOGNIZER(r1) = test_recognizer_create(&plain_data, nullptr);
  NEW_RECOGNIZER(r2) = test_recognizer_create(&plain_data, nullptr);
  NEW_RECOGNIZER(t) = test_recognizer_create(&t_data, nullptr);
  recognizer_set_simultaneous_with(r1, prv_simultaneous_with_cb);
  recognizer_add_to_list(r1, &list);
  recognizer_add_to_list(r2, &list);
  recognizer_add_to_list(t, &list);
  recognizer_set_manager(r1, &manager);
  recognizer_set_manager(r2, &manager);
  recognizer_set_manager(t, &manager);

  recognizer_manager_handle_touch_event(&(TouchEvent){.type = TouchEvent_Touchdown}, &manager);

  pbl_test_assert_eq(recognizer_get_state(t), RecognizerState_Completed);
  pbl_test_assert_eq(recognizer_get_state(r2), RecognizerState_Failed);   // plain: failed
  pbl_test_assert_eq(recognizer_get_state(r1), RecognizerState_Possible); // simultaneous: spared
  // r1 can still start a gesture, so the manager must NOT have reset back to WaitForTouchdown.
  pbl_test_assert(manager.state != RecognizerManagerState_WaitForTouchdown);

  recognizer_remove_from_list(r1, &list);
  recognizer_remove_from_list(r2, &list);
  recognizer_remove_from_list(t, &list);
}
