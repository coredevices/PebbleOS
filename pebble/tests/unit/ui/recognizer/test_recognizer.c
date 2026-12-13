/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <pebble/graphics/ui/recognizer/recognizer_manager.h>
#include <subsys/graphics/ui/recognizer/recognizer.h>
#include <subsys/graphics/ui/recognizer/recognizer_impl.h>

// Stubs
#include "test_recognizer_impl.h"

static bool s_manager_state_change = false;
void recognizer_manager_handle_state_change(RecognizerManager *manager, Recognizer *changed) {
  s_manager_state_change = true;
}

static TestImplData s_test_impl_data;

// setup and teardown
PBL_TEST_SETUP(recognizer) {
  s_test_impl_data = (TestImplData){};
}

PBL_TEST_TEARDOWN(recognizer) {
}

// tests
PBL_TEST(recognizer, create_with_data) {
  int sub_data;
  void *dummy = &sub_data;
  RecognizerImpl s_test_impl = {.handle_touch_event = dummy, .cancel = dummy, .reset = dummy};
  Recognizer *r = recognizer_create_with_data(&s_test_impl, &s_test_impl_data,
                                              sizeof(s_test_impl_data), dummy, &sub_data);
  pbl_test_assert(r != nullptr);
  pbl_test_assert_ptr_eq(r->impl, &s_test_impl);
  pbl_test_assert_mem_eq(r->impl_data, &s_test_impl_data, sizeof(s_test_impl_data));
  pbl_test_assert_ptr_eq(r->subscriber.event, dummy);
  pbl_test_assert_ptr_eq(r->subscriber.data, &sub_data);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert_eq(r->flags, 0);
  pbl_test_assert_ptr_eq(r->simultaneous_with_cb, nullptr);
  pbl_test_assert_ptr_eq(r->fail_after, nullptr);

  pbl_test_assert_panic(recognizer_create_with_data(nullptr, &s_test_impl_data,
                                                    sizeof(s_test_impl_data), dummy, nullptr));
  pbl_test_assert_panic(
      recognizer_create_with_data(&s_test_impl, nullptr, sizeof(s_test_impl_data), dummy, nullptr));
  pbl_test_assert_panic(
      recognizer_create_with_data(&s_test_impl, &s_test_impl_data, 0, dummy, nullptr));
  pbl_test_assert_ptr_eq(nullptr,
                         recognizer_create_with_data(&s_test_impl, &s_test_impl_data,
                                                     sizeof(s_test_impl_data), nullptr, nullptr));
  s_test_impl.handle_touch_event = nullptr;
  pbl_test_assert_panic(recognizer_create_with_data(&s_test_impl, &s_test_impl_data,
                                                    sizeof(s_test_impl_data), dummy, nullptr));
  s_test_impl.handle_touch_event = dummy;
  s_test_impl.reset = nullptr;
  pbl_test_assert_panic(recognizer_create_with_data(&s_test_impl, &s_test_impl_data,
                                                    sizeof(s_test_impl_data), dummy, nullptr));
  s_test_impl.reset = dummy;
  s_test_impl.cancel = nullptr;
  pbl_test_assert_panic(recognizer_create_with_data(&s_test_impl, &s_test_impl_data,
                                                    sizeof(s_test_impl_data), dummy, nullptr));

  recognizer_destroy(r);
}

PBL_TEST(recognizer, transition_state) {
  RecognizerEvent event_type = -1;
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, &event_type);
  // Test that manager state change handler is called when not called from a touch event handler
  recognizer_transition_state(r, RecognizerState_Failed);
  pbl_test_assert_eq(r->state, RecognizerState_Failed);
  pbl_test_assert(s_manager_state_change);
  pbl_test_assert_eq(event_type, (RecognizerEvent)-1);

  r->state = RecognizerState_Possible;
  s_manager_state_change = false;
  recognizer_transition_state(r, RecognizerState_Completed);
  pbl_test_assert_eq(r->state, RecognizerState_Completed);
  pbl_test_assert(s_manager_state_change);
  pbl_test_assert_eq(event_type, RecognizerEvent_Completed);

  s_manager_state_change = false;
  r->handling_touch_event = true;
  r->state = RecognizerState_Possible;
  event_type = -1;
  recognizer_transition_state(r, RecognizerState_Failed);
  pbl_test_assert(!s_manager_state_change);
  pbl_test_assert_eq(r->state, RecognizerState_Failed);
  pbl_test_assert_eq(event_type, (RecognizerEvent)-1);

  // Test that invalid state transitions get caught by asserts
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Completed));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Started));

  r->state = RecognizerState_Possible;
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Possible));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Updated));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Cancelled));

  recognizer_transition_state(r, RecognizerState_Started);
  pbl_test_assert_eq(r->state, RecognizerState_Started);
  pbl_test_assert_eq(event_type, RecognizerEvent_Started);
  pbl_test_assert(!s_manager_state_change);
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Failed));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Possible));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Started));

  recognizer_transition_state(r, RecognizerState_Updated);
  pbl_test_assert_eq(r->state, RecognizerState_Updated);
  pbl_test_assert_eq(event_type, RecognizerEvent_Updated);
  pbl_test_assert(!s_manager_state_change);
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Failed));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Possible));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Started));

  event_type = -1;
  recognizer_transition_state(r, RecognizerState_Updated);
  pbl_test_assert_eq(event_type, RecognizerEvent_Updated);
  pbl_test_assert_eq(r->state, RecognizerState_Updated);
  pbl_test_assert(!s_manager_state_change);

  recognizer_transition_state(r, RecognizerState_Completed);
  pbl_test_assert_eq(event_type, RecognizerEvent_Completed);
  pbl_test_assert_eq(r->state, RecognizerState_Completed);
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Failed));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Possible));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Started));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Updated));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Cancelled));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Completed));

  r->state = RecognizerState_Updated;
  recognizer_transition_state(r, RecognizerState_Cancelled);
  pbl_test_assert_eq(event_type, RecognizerEvent_Cancelled);
  pbl_test_assert_eq(r->state, RecognizerState_Cancelled);
  pbl_test_assert(!s_manager_state_change);
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Failed));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Possible));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Started));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Updated));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Cancelled));
  pbl_test_assert_panic(recognizer_transition_state(r, RecognizerState_Completed));

  r->state = RecognizerState_Started;
  event_type = -1;
  recognizer_transition_state(r, RecognizerState_Cancelled);
  pbl_test_assert_eq(event_type, RecognizerEvent_Cancelled);
  pbl_test_assert_eq(r->state, RecognizerState_Cancelled);
  pbl_test_assert(!s_manager_state_change);

  r->state = RecognizerState_Started;
  recognizer_transition_state(r, RecognizerState_Completed);
  pbl_test_assert_eq(event_type, RecognizerEvent_Completed);
  pbl_test_assert_eq(r->state, RecognizerState_Completed);
  pbl_test_assert(!s_manager_state_change);

  r->state = RecognizerState_Possible;
  recognizer_transition_state(r, RecognizerState_Completed);
  pbl_test_assert_eq(r->state, RecognizerState_Completed);
  pbl_test_assert(!s_manager_state_change);
}

PBL_TEST(recognizer, set_failed) {
  bool failed = false;
  s_test_impl_data.failed = &failed;
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);

  recognizer_set_failed(r);
  pbl_test_assert_eq(r->state, RecognizerState_Failed);
  pbl_test_assert(failed);

  // Failed -> Failed invalid transition
  pbl_test_assert_panic(recognizer_set_failed(r));

  // (!Possible) -> Failed invalid transition
  r->state = RecognizerState_Started;
  pbl_test_assert_panic(recognizer_set_failed(r));

  r->state = RecognizerState_Completed;
  pbl_test_assert_panic(recognizer_set_failed(r));
}

static void prv_sub_destroy(const Recognizer *r) {
  bool *destroyed = recognizer_get_user_data(r);
  *destroyed = true;
}

PBL_TEST(recognizer, destroy) {
  bool impl_destroyed = false;
  s_test_impl_data.destroyed = &impl_destroyed;

  bool sub_destroyed = false;
  Recognizer *r = test_recognizer_create(&s_test_impl_data, &sub_destroyed);
  test_recognizer_enable_on_destroy();
  recognizer_set_on_destroy(r, prv_sub_destroy);

  // can't destroy a recognizer if it is owned
  r->is_owned = true;
  recognizer_destroy(r);
  pbl_test_assert(!impl_destroyed);
  pbl_test_assert(!sub_destroyed);

  r->is_owned = false;
  recognizer_destroy(r);
  pbl_test_assert(impl_destroyed);
  pbl_test_assert(sub_destroyed);
}

PBL_TEST(recognizer, reset) {
  bool reset = false;
  bool cancelled = false;
  s_test_impl_data.reset = &reset;
  s_test_impl_data.cancelled = &cancelled;

  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);
  recognizer_reset(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(reset);
  pbl_test_assert(!cancelled);

  reset = false;
  r->state = RecognizerState_Failed;
  recognizer_reset(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(reset);
  pbl_test_assert(!cancelled);

  reset = false;
  r->state = RecognizerState_Cancelled;
  recognizer_reset(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(reset);
  pbl_test_assert(!cancelled);

  reset = false;
  r->state = RecognizerState_Completed;
  recognizer_reset(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(reset);
  pbl_test_assert(!cancelled);

  reset = false;
  r->state = RecognizerState_Started;
  recognizer_reset(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(reset);
  pbl_test_assert(cancelled);

  reset = false;
  cancelled = false;
  r->state = RecognizerState_Updated;
  recognizer_reset(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(reset);
  pbl_test_assert(cancelled);
}

PBL_TEST(recognizer, reset_preserves_owned) {
  RecognizerList list = {nullptr};
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);

  recognizer_add_to_list(r, &list);
  pbl_test_assert(r->is_owned);
  pbl_test_assert(list_contains(list.node, &r->node));

  // Reset must not clear is_owned (it used to wipe the whole flags word)
  recognizer_reset(r);
  pbl_test_assert(r->is_owned);
  pbl_test_assert(list_contains(list.node, &r->node));

  // With ownership preserved, removal actually unlinks the node
  recognizer_remove_from_list(r, &list);
  pbl_test_assert(!r->is_owned);
  pbl_test_assert(!list_contains(list.node, &r->node));
  pbl_test_assert_ptr_eq(list.node, nullptr);
}

PBL_TEST(recognizer, reset_owned_not_freed_on_destroy) {
  bool impl_destroyed = false;
  s_test_impl_data.destroyed = &impl_destroyed;

  RecognizerList list = {nullptr};
  Recognizer *r = test_recognizer_create(&s_test_impl_data, nullptr);
  test_recognizer_enable_on_destroy();

  recognizer_add_to_list(r, &list);

  // Reset while owned used to clear is_owned, letting destroy free a still-linked node
  recognizer_reset(r);
  recognizer_destroy(r);
  pbl_test_assert(!impl_destroyed);
  pbl_test_assert(r->is_owned);
  pbl_test_assert(list_contains(list.node, &r->node));

  // Detaching first leaves no freed-but-linked node behind
  recognizer_remove_from_list(r, &list);
  pbl_test_assert_ptr_eq(list.node, nullptr);
  recognizer_destroy(r);
  pbl_test_assert(impl_destroyed);
}

static void prv_static_event(const Recognizer *recognizer, RecognizerEvent event) {
}

static bool s_static_impl_destroyed;
static void prv_static_impl_on_destroy(Recognizer *recognizer) {
  s_static_impl_destroyed = true;
}

static void prv_static_sub_on_destroy(const Recognizer *recognizer) {
  bool *destroyed = recognizer_get_user_data(recognizer);
  *destroyed = true;
}

static void prv_static_handle(Recognizer *recognizer, const TouchEvent *touch_event) {
}

static bool prv_static_cancel(Recognizer *recognizer) {
  return false;
}

static void prv_static_reset(Recognizer *recognizer) {
}

PBL_TEST(recognizer, init_static) {
  RecognizerImpl impl = {
    .handle_touch_event = prv_static_handle,
    .cancel = prv_static_cancel,
    .reset = prv_static_reset,
    .on_destroy = prv_static_impl_on_destroy,
  };
  int impl_data = 42;
  bool sub_destroyed = false;
  s_static_impl_destroyed = false;

  // Stack storage - if destroy erroneously frees it, free() would abort the test
  RECOGNIZER_STATIC_STORAGE(storage, sizeof(impl_data));
  Recognizer *r = recognizer_init_static_with_data(storage, &impl, &impl_data, sizeof(impl_data),
                                                   prv_static_event, &sub_destroyed);
  pbl_test_assert(r != nullptr);
  pbl_test_assert_ptr_eq(r, (Recognizer *)storage);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(r->is_static);
  pbl_test_assert(!r->is_owned);
  pbl_test_assert_ptr_eq(r->impl, &impl);
  pbl_test_assert_eq(*(int *)recognizer_get_impl_data(r, &impl), 42);

  recognizer_set_on_destroy(r, prv_static_sub_on_destroy);

  // Both destructors run, but the caller storage is not freed
  recognizer_destroy(r);
  pbl_test_assert(s_static_impl_destroyed);
  pbl_test_assert(sub_destroyed);
  // Storage still valid (not freed/scrubbed)
  pbl_test_assert_ptr_eq(r->impl, &impl);

  // Invalid args are still rejected
  pbl_test_assert_panic(recognizer_init_static_with_data(
      nullptr, &impl, &impl_data, sizeof(impl_data), prv_static_event, nullptr));
  pbl_test_assert_ptr_eq(
      nullptr, recognizer_init_static_with_data(storage, &impl, &impl_data, sizeof(impl_data),
                                                nullptr, nullptr));
}

PBL_TEST(recognizer, cancel) {
  bool cancelled = false;
  s_test_impl_data.cancelled = &cancelled;
  RecognizerEvent rec_event = -1;

  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, &rec_event);
  recognizer_cancel(r);
  pbl_test_assert_eq(r->state, RecognizerState_Possible);
  pbl_test_assert(!cancelled);
  pbl_test_assert_eq(rec_event, (RecognizerEvent)-1);

  r->state = RecognizerState_Failed;
  recognizer_cancel(r);
  pbl_test_assert_eq(r->state, RecognizerState_Failed);
  pbl_test_assert(!cancelled);
  pbl_test_assert_eq(rec_event, (RecognizerEvent)-1);

  r->state = RecognizerState_Cancelled;
  recognizer_cancel(r);
  pbl_test_assert_eq(r->state, RecognizerState_Cancelled);
  pbl_test_assert(!cancelled);
  pbl_test_assert_eq(rec_event, (RecognizerEvent)-1);

  r->state = RecognizerState_Completed;
  recognizer_cancel(r);
  pbl_test_assert_eq(r->state, RecognizerState_Completed);
  pbl_test_assert(!cancelled);
  pbl_test_assert_eq(rec_event, (RecognizerEvent)-1);

  r->state = RecognizerState_Started;
  recognizer_cancel(r);
  pbl_test_assert_eq(r->state, RecognizerState_Cancelled);
  pbl_test_assert(cancelled);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Cancelled);

  cancelled = false;
  r->state = RecognizerState_Updated;
  rec_event = -1;
  recognizer_cancel(r);
  pbl_test_assert_eq(r->state, RecognizerState_Cancelled);
  pbl_test_assert(cancelled);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Cancelled);
}

PBL_TEST(recognizer, handle_touch_events) {
  RecognizerEvent rec_event = -1;
  TouchEvent last_touch_event = {.type = TouchEvent_Liftoff};
  RecognizerState new_state;
  bool updated = false;
  s_test_impl_data.last_touch_event = &last_touch_event;
  s_test_impl_data.new_state = &new_state;
  s_test_impl_data.updated = &updated;
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, &rec_event);

  new_state = RecognizerState_Possible;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Touchdown});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Touchdown);
  pbl_test_assert(!updated);

  new_state = RecognizerState_Completed;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Liftoff});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Liftoff);
  pbl_test_assert(updated);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Completed);

  r->state = RecognizerState_Possible;
  updated = false;
  new_state = RecognizerState_Started;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Touchdown});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Touchdown);
  pbl_test_assert(updated);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Started);

  updated = false;
  new_state = RecognizerState_Updated;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_PositionUpdate});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_PositionUpdate);
  pbl_test_assert(updated);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Updated);

  updated = false;
  new_state = RecognizerState_Cancelled;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Liftoff});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Liftoff);
  pbl_test_assert(updated);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Cancelled);

  // Should not pass touch events to recognizers that are not active
  pbl_test_assert_panic(recognizer_handle_touch_event(r, &(TouchEvent){}));

  // Should not pass null touch events
  r->state = RecognizerState_Possible;
  pbl_test_assert_panic(recognizer_handle_touch_event(r, nullptr));
}

PBL_TEST(recognizer, handle_touch_events_fail_after) {
  RecognizerEvent rec_event = -1;
  RecognizerState new_state;
  bool updated = false;
  TouchEvent last_touch_event = {.type = TouchEvent_Liftoff};
  s_test_impl_data.new_state = &new_state;
  s_test_impl_data.updated = &updated;
  s_test_impl_data.last_touch_event = &last_touch_event;

  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, &rec_event);
  NEW_RECOGNIZER(fail) = test_recognizer_create(&s_test_impl_data, nullptr);
  recognizer_set_fail_after(r, fail);

  new_state = RecognizerState_Completed;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Touchdown});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Liftoff);
  pbl_test_assert(!updated);

  fail->state = RecognizerState_Failed;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Touchdown});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Touchdown);
  pbl_test_assert(updated);
  pbl_test_assert_eq(rec_event, RecognizerEvent_Completed);
}

static bool s_allow;

static bool prv_filter(const Recognizer *recognizer, const TouchEvent *touch_event) {
  return s_allow;
}

PBL_TEST(recognizer, handle_touch_events_filter_cb) {
  RecognizerState new_state;
  bool updated = false;
  TouchEvent last_touch_event = {.type = TouchEvent_Liftoff};
  s_test_impl_data.new_state = &new_state;
  s_test_impl_data.updated = &updated;
  s_test_impl_data.last_touch_event = &last_touch_event;

  s_allow = false;
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);
  recognizer_set_touch_filter(r, prv_filter);

  new_state = RecognizerState_Completed;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Touchdown});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Liftoff);
  pbl_test_assert(!updated);

  s_allow = true;
  recognizer_handle_touch_event(r, &(TouchEvent){.type = TouchEvent_Touchdown});
  pbl_test_assert_eq(last_touch_event.type, TouchEvent_Touchdown);
  pbl_test_assert(updated);
  pbl_test_assert_eq(r->state, new_state);
}

bool s_simultaneous = false;
static bool prv_simultaneous_with_cb(const Recognizer *recognizer,
                                     const Recognizer *simultaneous_with) {
  return s_simultaneous;
}

PBL_TEST(recognizer, set_simultaneous_with) {
  NEW_RECOGNIZER(r1) = test_recognizer_create(&s_test_impl_data, nullptr);
  NEW_RECOGNIZER(r2) = test_recognizer_create(&s_test_impl_data, nullptr);

  s_simultaneous = false;
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(nullptr, nullptr));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(r1, nullptr));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(nullptr, r2));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(r1, r2));

  recognizer_set_simultaneous_with(r1, prv_simultaneous_with_cb);
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(nullptr, nullptr));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(r1, nullptr));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(nullptr, r2));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(r1, r2));

  s_simultaneous = true;
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(nullptr, nullptr));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(r1, nullptr));
  pbl_test_assert(!recognizer_should_evaluate_simultaneously(nullptr, r2));
  pbl_test_assert(recognizer_should_evaluate_simultaneously(r1, r2));
}

PBL_TEST(recognizer, add_remove_list) {
  RecognizerList list = {nullptr};
  NEW_RECOGNIZER(r1) = test_recognizer_create(&s_test_impl_data, nullptr);
  NEW_RECOGNIZER(r2) = test_recognizer_create(&s_test_impl_data, nullptr);

  recognizer_add_to_list(r1, &list);
  recognizer_add_to_list(r2, &list);
  pbl_test_assert_eq(list_count(list.node), 2);
  pbl_test_assert(list_contains(list.node, &r1->node));
  pbl_test_assert(list_contains(list.node, &r2->node));
  pbl_test_assert(r1->is_owned);
  pbl_test_assert(r2->is_owned);

  recognizer_remove_from_list(r1, &list);
  pbl_test_assert(!list_contains(list.node, &r1->node));
  pbl_test_assert(!r1->is_owned);

  recognizer_remove_from_list(r1, &list);
  pbl_test_assert(!r1->is_owned);
}

static int s_list_idx = 0;
static bool prv_list_iterator(Recognizer *recognizer, void *context) {
  const char *names[] = {"R1", "R2", "R3"};
  pbl_test_assert(s_list_idx < PBL_ARRAY_SIZE(names));
  char s[20];
  snprintf(s, sizeof(s), "%s != %s", (const char *)recognizer->subscriber.data, names[s_list_idx]);
  pbl_test_assert_msg(strcmp(recognizer->subscriber.data, names[s_list_idx++]) == 0, "%s", s);

  return (s_list_idx < *((int *)context));
}

PBL_TEST(recognizer, list_iterate) {
  NEW_RECOGNIZER(r1) = test_recognizer_create(&s_test_impl_data, "R1");
  NEW_RECOGNIZER(r2) = test_recognizer_create(&s_test_impl_data, "R2");
  NEW_RECOGNIZER(r3) = test_recognizer_create(&s_test_impl_data, "R3");

  RecognizerList list = {nullptr};
  recognizer_add_to_list(r1, &list);
  recognizer_add_to_list(r2, &list);
  recognizer_add_to_list(r3, &list);

  s_list_idx = 0;
  int end = 4;
  recognizer_list_iterate(&list, prv_list_iterator, &end);
  pbl_test_assert_eq(s_list_idx, 3);

  end = 2;
  s_list_idx = 0;
  recognizer_list_iterate(&list, prv_list_iterator, &end);
  pbl_test_assert_eq(s_list_idx, 2);
}

PBL_TEST(recognizer, set_fail_after_rejects_cycles) {
  NEW_RECOGNIZER(a) = test_recognizer_create(&s_test_impl_data, nullptr);
  NEW_RECOGNIZER(b) = test_recognizer_create(&s_test_impl_data, nullptr);
  NEW_RECOGNIZER(c) = test_recognizer_create(&s_test_impl_data, nullptr);

  recognizer_set_fail_after(a, b);
  recognizer_set_fail_after(b, c);
  pbl_test_assert_ptr_eq(a->fail_after, b);
  pbl_test_assert_ptr_eq(b->fail_after, c);

  // Direct two-cycle rejected: b -> a would close a <-> b.
  recognizer_set_fail_after(b, a);
  pbl_test_assert_ptr_eq(b->fail_after, c);

  // Transitive cycle rejected too: c -> a would close a -> b -> c -> a, and every member of the
  // ring would wait forever on another's failure.
  recognizer_set_fail_after(c, a);
  pbl_test_assert_ptr_eq(c->fail_after, nullptr);
}

PBL_TEST(recognizer, get_impl_data_rejects_bad_input) {
  NEW_RECOGNIZER(r) = test_recognizer_create(&s_test_impl_data, nullptr);
  static const RecognizerImpl s_other_impl = {};

  // NULL recognizer: reachable from the SDK typed getters with app input; reject, don't assert.
  pbl_test_assert_ptr_eq(recognizer_get_impl_data(nullptr, r->impl), nullptr);
  // Wrong impl: NULL rather than the raw impl_data of a different recognizer type.
  pbl_test_assert_ptr_eq(recognizer_get_impl_data(r, &s_other_impl), nullptr);
  // Matching impl still resolves.
  pbl_test_assert(recognizer_get_impl_data(r, r->impl) != nullptr);
}
