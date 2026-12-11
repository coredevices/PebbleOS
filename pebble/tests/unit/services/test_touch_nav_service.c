/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <fake_pebble_tasks.h>
#include <pbl_test.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/recognizer/touch_nav.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/touch/touch_nav_service.h>
#include <pebble/syscall/syscall.h>

void sys_touch_set_action_bar(const GRect *frame, uint8_t icon_mask);

// Not reached: no touch is dispatched.
RecognizerList *window_get_recognizer_list(Window *window) {
  return nullptr;
}

RecognizerManager *window_get_recognizer_manager(Window *window) {
  return nullptr;
}

struct Layer *window_get_root_layer(const Window *window) {
  return nullptr;
}

bool sys_touch_nav_enabled(void) {
  return false;
}

bool sys_touch_app_nav_active(void) {
  return false;
}

// What happened, in order: synchronous effects and the callbacks run on each task.
static char s_log[512];

static void prv_log(const char *what) {
  if (s_log[0] != '\0') {
    strncat(s_log, " ", sizeof(s_log) - strlen(s_log) - 1);
  }
  strncat(s_log, what, sizeof(s_log) - strlen(s_log) - 1);
}

void touch_set_nav_enabled(bool enabled) {
  prv_log(enabled ? "nav_on" : "nav_off");
}

void touch_set_system_hold(bool held) {
  prv_log(held ? "hold" : "release");
}

void touch_release_active(void) {
  prv_log("liftoff");
}

void modal_touch_nav_subscribe(void) {
  prv_log("kernel_sub");
}

void modal_touch_nav_unsubscribe(void) {
  prv_log("kernel_unsub");
}

void app_touch_nav_subscribe(void) {
  prv_log("app_sub");
}

void app_touch_nav_resync(void) {
  prv_log("app_resync");
}

// Callbacks queued to Main and to the app, run when the test drains the queues.
#define MAX_CALLBACKS 8

struct callback_queue {
  CallbackEventCallback cbs[MAX_CALLBACKS];
  int count;
};

static struct callback_queue s_kernel_queue;
static struct callback_queue s_app_queue;

static void prv_queue(struct callback_queue *queue, CallbackEventCallback cb) {
  pbl_test_assert_lt(queue->count, MAX_CALLBACKS);
  queue->cbs[queue->count++] = cb;
}

static void prv_drain(struct callback_queue *queue) {
  for (int i = 0; i < queue->count; i++) {
    queue->cbs[i](nullptr);
  }
  queue->count = 0;
}

void launcher_task_add_callback(CallbackEventCallback callback, void *data) {
  prv_queue(&s_kernel_queue, callback);
}

void process_manager_send_callback_event_to_process(PebbleTask task, void (*callback)(void *),
                                                    void *data) {
  pbl_test_assert_eq(task, PebbleTask_App);
  prv_queue(&s_app_queue, callback);
}

static TouchNavState s_app_state;
static TouchNavState s_modal_state;

TouchNavState *app_state_get_touch_nav_state(void) {
  return &s_app_state;
}

TouchNavState *modal_manager_get_touch_nav_state(void) {
  return &s_modal_state;
}

PBL_TEST_SETUP(touch_nav_service) {
  s_log[0] = '\0';
  s_kernel_queue.count = 0;
  s_app_queue.count = 0;
  memset(&s_app_state, 0, sizeof(s_app_state));
  memset(&s_modal_state, 0, sizeof(s_modal_state));
  stub_pebble_tasks_set_current(PebbleTask_Main);
}

PBL_TEST(touch_nav_service, enable) {
  touch_nav_set_enabled(true);

  // The gate flips right away, the rest is left to the tasks.
  pbl_test_assert_str_eq(s_log, "nav_on");
  pbl_test_assert_eq(s_kernel_queue.count, 1);
  pbl_test_assert_eq(s_app_queue.count, 1);

  prv_drain(&s_kernel_queue);
  pbl_test_assert_str_eq(s_log, "nav_on kernel_sub hold");

  // A running app starts navigating without a relaunch.
  prv_drain(&s_app_queue);
  pbl_test_assert_str_eq(s_log, "nav_on kernel_sub hold app_sub");
}

PBL_TEST(touch_nav_service, disable) {
  touch_nav_set_enabled(false);

  pbl_test_assert_str_eq(s_log, "nav_off liftoff");
  pbl_test_assert_eq(s_kernel_queue.count, 2);
  pbl_test_assert_eq(s_app_queue.count, 1);

  // The hold outlives the kernel unsubscribe.
  prv_drain(&s_kernel_queue);
  pbl_test_assert_str_eq(s_log, "nav_off liftoff kernel_unsub release");

  // An app that opted in may keep its own navigation: it is re-evaluated, not cut off.
  prv_drain(&s_app_queue);
  pbl_test_assert_str_eq(s_log, "nav_off liftoff kernel_unsub release app_resync");
}

PBL_TEST(touch_nav_service, master_changed_resyncs_the_app) {
  touch_nav_master_changed();

  pbl_test_assert_str_eq(s_log, "");
  pbl_test_assert_eq(s_kernel_queue.count, 0);
  prv_drain(&s_app_queue);
  pbl_test_assert_str_eq(s_log, "app_resync");
}

PBL_TEST(touch_nav_service, action_bar_of_the_app) {
  const GRect frame = GRect(114, 0, 30, 168);

  stub_pebble_tasks_set_current(PebbleTask_App);
  sys_touch_set_action_bar(&frame, 0x5);

  pbl_test_assert(s_app_state.action_bar.present);
  pbl_test_assert(grect_equal(&s_app_state.action_bar.frame, &frame));
  pbl_test_assert_eq(s_app_state.action_bar.icon_mask, 0x5);
  pbl_test_assert(!s_modal_state.action_bar.present);

  sys_touch_set_action_bar(nullptr, 0);
  pbl_test_assert(!s_app_state.action_bar.present);
}

PBL_TEST(touch_nav_service, action_bar_of_a_modal) {
  const GRect frame = GRect(170, 10, 30, 200);

  stub_pebble_tasks_set_current(PebbleTask_Main);
  sys_touch_set_action_bar(&frame, 0x7);

  pbl_test_assert(s_modal_state.action_bar.present);
  pbl_test_assert(grect_equal(&s_modal_state.action_bar.frame, &frame));
  pbl_test_assert_eq(s_modal_state.action_bar.icon_mask, 0x7);
  pbl_test_assert(!s_app_state.action_bar.present);
}

PBL_TEST(touch_nav_service, other_tasks_have_no_action_bar) {
  const GRect frame = GRect(0, 0, 30, 30);

  stub_pebble_tasks_set_current(PebbleTask_Worker);
  sys_touch_set_action_bar(&frame, 0x7);

  pbl_test_assert(!s_app_state.action_bar.present);
  pbl_test_assert(!s_modal_state.action_bar.present);
}
