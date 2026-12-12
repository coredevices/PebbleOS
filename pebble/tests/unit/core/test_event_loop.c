/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pebble_tasks.h"

#include <stdlib.h>

#include <pbl/kernel/work.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/boot/bootbit.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/core/input_buttons.h>
#include <pebble/core/main_queue.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_run_state.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/runlevel.h>
#include <pebble/services/touch/touch.h>
#include <pebble/services/touch/touch_session.h>
#include <pebble/shell/prefs.h>
#include <pebble/ui/modals/modal_manager.h>

DEFINE_FFF_GLOBALS;

// Buttons and force quit
FAKE_VALUE_FUNC(bool, pbl_delayed_work_reschedule, struct pbl_workq *, struct pbl_delayed_work *,
                pbl_timeout_t);
FAKE_VALUE_FUNC(bool, pbl_delayed_work_cancel, struct pbl_delayed_work *);
FAKE_VALUE_FUNC(bool, low_power_is_active);
FAKE_VALUE_FUNC(bool, factory_reset_ongoing);
FAKE_VOID_FUNC(app_manager_force_quit_to_launcher);
FAKE_VALUE_FUNC(bool, app_manager_is_watchface_running);
FAKE_VALUE_FUNC(ProcessAppRunLevel, process_metadata_get_run_level, const PebbleProcessMd *);
FAKE_VALUE_FUNC(bool, shell_prefs_can_coredump_on_request);
FAKE_VOID_FUNC(light_button_pressed);
FAKE_VOID_FUNC(light_button_released);
FAKE_VOID_FUNC(app_idle_timeout_refresh);
FAKE_VALUE_FUNC(bool, compositor_is_animating);
FAKE_VALUE_FUNC(bool, modal_manager_get_enabled);
FAKE_VALUE_FUNC(ModalProperty, modal_manager_get_properties);
FAKE_VOID_FUNC(modal_manager_handle_button, ButtonId, bool);
FAKE_VOID_FUNC(watchface_handle_button, ButtonId, bool);

// Battery, backlight, render
FAKE_VALUE_FUNC(bool, battery_is_usb_connected);
FAKE_VOID_FUNC(battery_state_handle_connection_event, bool);
FAKE_VOID_FUNC(light_enable_interaction);
FAKE_VOID_FUNC(stationary_handle_battery_connection_change_event);
FAKE_VOID_FUNC(compositor_app_render_ready);
FAKE_VALUE_FUNC(bool, backlight_is_motion_enabled);
FAKE_VALUE_FUNC(bool, do_not_disturb_is_active);
FAKE_VALUE_FUNC(bool, alerts_preferences_dnd_get_motion_backlight);
FAKE_VALUE_FUNC(bool, alerts_preferences_dnd_get_touch_backlight);
FAKE_VALUE_FUNC(BacklightTouchWake, backlight_get_touch_wake);
FAKE_VOID_FUNC(light_enable, bool);

// Touch
FAKE_VOID_FUNC(touch_session_arm, TouchSessionArmSource);
FAKE_VALUE_FUNC(bool, touch_session_is_active);
FAKE_VOID_FUNC(touch_session_extend);
FAKE_VOID_FUNC(touch_session_reset);
FAKE_VALUE_FUNC(bool, touch_nav_enabled);
FAKE_VALUE_FUNC(bool, touch_app_nav_active);
FAKE_VALUE_FUNC(bool, touch_has_app_subscribers);
FAKE_VALUE_FUNC(bool, touch_service_is_globally_enabled);
FAKE_VOID_FUNC(light_touch_down);
FAKE_VOID_FUNC(light_touch_moved);
FAKE_VOID_FUNC(light_touch_up);
FAKE_VOID_FUNC(app_idle_timeout_touch_down);
FAKE_VOID_FUNC(app_idle_timeout_touch_up);
FAKE_VOID_FUNC(touch_wake_gate_stamp, TouchEvent *, TouchWakeGateResult);
FAKE_VALUE_FUNC(LegacyAppRenderMode, shell_prefs_get_legacy_app_render_mode);
FAKE_VOID_FUNC(touch_deliver, const TouchEvent *, bool);

// Processes
FAKE_VALUE_FUNC(uint32_t, launcher_panic_get_current_error);
FAKE_VOID_FUNC(process_manager_launch_process, const ProcessLaunchConfig *);
FAKE_VOID_FUNC(process_manager_handle_kill_event, const PebbleKillEvent *);
FAKE_VOID_FUNC(event_service_handle_subscription, PebbleSubscriptionEvent *);

// Extended events
FAKE_VOID_FUNC(debounced_connection_service_handle_event, PebbleCommSessionEvent *);
FAKE_VOID_FUNC(put_bytes_handle_comm_session_event, const PebbleCommSessionEvent *);
FAKE_VOID_FUNC(app_run_state_send_update, const Uuid *, AppState);
FAKE_VOID_FUNC(shell_event_loop_handle_event, PebbleEvent *);

// Main loop
FAKE_VOID_FUNC(process_manager_init);
FAKE_VOID_FUNC(app_manager_init);
FAKE_VOID_FUNC(vibes_init);
FAKE_VOID_FUNC(clock_hourly_chime_arm);
FAKE_VOID_FUNC(battery_charger_init);
FAKE_VOID_FUNC(battery_monitor_init);
FAKE_VOID_FUNC(ecompass_service_init);
FAKE_VOID_FUNC(tick_timer_service_init);
FAKE_VOID_FUNC(debounced_connection_service_init);
FAKE_VOID_FUNC(event_service_system_init);
FAKE_VOID_FUNC(modal_manager_init);
FAKE_VOID_FUNC(shell_event_loop_init);
FAKE_VOID_FUNC(stationary_init);
FAKE_VOID_FUNC(services_set_runlevel, RunLevel);
FAKE_VOID_FUNC(language_pack_set_resource, uint32_t);
FAKE_VALUE_FUNC(uint32_t, shell_prefs_get_language_resource_id);
FAKE_VOID_FUNC(app_manager_start_first_app);
FAKE_VALUE_FUNC(uint8_t, input_buttons_get_state);
FAKE_VALUE_FUNC(AppInstallId, worker_manager_get_default_install_id);
FAKE_VOID_FUNC(pbl_task_wdt_set_waiting, bool);
FAKE_VOID_FUNC(event_cleanup, PebbleEvent *);
FAKE_VOID_FUNC(modal_manager_event_loop_upkeep);

#define FAKES(FAKE)                                       \
  FAKE(pbl_delayed_work_reschedule)                       \
  FAKE(pbl_delayed_work_cancel)                           \
  FAKE(low_power_is_active)                               \
  FAKE(factory_reset_ongoing)                             \
  FAKE(app_manager_force_quit_to_launcher)                \
  FAKE(app_manager_is_watchface_running)                  \
  FAKE(process_metadata_get_run_level)                    \
  FAKE(shell_prefs_can_coredump_on_request)               \
  FAKE(light_button_pressed)                              \
  FAKE(light_button_released)                             \
  FAKE(app_idle_timeout_refresh)                          \
  FAKE(compositor_is_animating)                           \
  FAKE(modal_manager_get_enabled)                         \
  FAKE(modal_manager_get_properties)                      \
  FAKE(modal_manager_handle_button)                       \
  FAKE(watchface_handle_button)                           \
  FAKE(battery_is_usb_connected)                          \
  FAKE(battery_state_handle_connection_event)             \
  FAKE(light_enable_interaction)                          \
  FAKE(stationary_handle_battery_connection_change_event) \
  FAKE(compositor_app_render_ready)                       \
  FAKE(backlight_is_motion_enabled)                       \
  FAKE(do_not_disturb_is_active)                          \
  FAKE(alerts_preferences_dnd_get_motion_backlight)       \
  FAKE(alerts_preferences_dnd_get_touch_backlight)        \
  FAKE(backlight_get_touch_wake)                          \
  FAKE(light_enable)                                      \
  FAKE(touch_session_arm)                                 \
  FAKE(touch_session_is_active)                           \
  FAKE(touch_session_extend)                              \
  FAKE(touch_session_reset)                               \
  FAKE(touch_nav_enabled)                                 \
  FAKE(touch_app_nav_active)                              \
  FAKE(touch_has_app_subscribers)                         \
  FAKE(touch_service_is_globally_enabled)                 \
  FAKE(light_touch_down)                                  \
  FAKE(light_touch_moved)                                 \
  FAKE(light_touch_up)                                    \
  FAKE(app_idle_timeout_touch_down)                       \
  FAKE(app_idle_timeout_touch_up)                         \
  FAKE(touch_wake_gate_stamp)                             \
  FAKE(shell_prefs_get_legacy_app_render_mode)            \
  FAKE(touch_deliver)                                     \
  FAKE(launcher_panic_get_current_error)                  \
  FAKE(process_manager_launch_process)                    \
  FAKE(process_manager_handle_kill_event)                 \
  FAKE(event_service_handle_subscription)                 \
  FAKE(debounced_connection_service_handle_event)         \
  FAKE(put_bytes_handle_comm_session_event)               \
  FAKE(app_run_state_send_update)                         \
  FAKE(shell_event_loop_handle_event)                     \
  FAKE(process_manager_init)                              \
  FAKE(services_set_runlevel)                             \
  FAKE(language_pack_set_resource)                        \
  FAKE(shell_prefs_get_language_resource_id)              \
  FAKE(app_manager_start_first_app)                       \
  FAKE(input_buttons_get_state)                           \
  FAKE(worker_manager_get_default_install_id)             \
  FAKE(pbl_task_wdt_set_waiting)                          \
  FAKE(event_cleanup)                                     \
  FAKE(modal_manager_event_loop_upkeep)

static PebbleProcessMd s_app_md = {.uuid = {0x12, 0x34}};

const PebbleProcessMd *app_manager_get_current_app_md(void) {
  return &s_app_md;
}

static GSize s_app_framebuffer_size;

void app_manager_get_framebuffer_size(GSize *size) {
  *size = s_app_framebuffer_size;
}

static GRect s_scaled_app_frame;
static GSize s_scaled_app_size;

GRect compositor_get_scaled_app_frame(GSize app_size) {
  s_scaled_app_size = app_size;
  return s_scaled_app_frame;
}

static uint64_t s_uptime_ticks;

uint64_t pbl_uptime_ticks(void) {
  return s_uptime_ticks;
}

static unsigned int s_fw_fail_count;

bool bootbit_test(enum bootbit bit) {
  const unsigned int strike = bit - BOOTBIT_FW_START_FAIL_STRIKE_ONE;
  return (strike < 2) && (s_fw_fail_count & (1U << strike));
}

static int s_num_core_dumps;

[[noreturn]] void reset_with_core_dump(bool is_forced) {
  s_num_core_dumps++;
  pbl_test_panic();
  pbl_test_fail("unexpected core dump");
  abort();
}

// Events posted with event_put().
#define MAX_EVENTS 16
static PebbleEvent s_posted[MAX_EVENTS];
static size_t s_num_posted;

void event_put(PebbleEvent *event) {
  pbl_test_assert_lt(s_num_posted, MAX_EVENTS);
  s_posted[s_num_posted++] = *event;
}

static bool s_in_isr;
static PebbleEvent s_posted_isr;
static size_t s_num_posted_isr;

bool pbl_in_isr(void) {
  return s_in_isr;
}

void event_put_isr(PebbleEvent *event) {
  s_posted_isr = *event;
  s_num_posted_isr++;
}

// Events the loop takes, and what it gave the event service after handling them. An event of
// type PEBBLE_NUM_EVENTS stands for a run that found no event.
static PebbleEvent s_script[MAX_EVENTS];
static size_t s_script_len;
static size_t s_script_pos;
static PebbleEvent s_handled[MAX_EVENTS];
static size_t s_num_handled;

bool event_take(PebbleEvent *event) {
  pbl_test_assert_lt(s_script_pos, s_script_len);
  *event = s_script[s_script_pos++];
  return event->type != PEBBLE_NUM_EVENTS;
}

bool main_queue_pending(void) {
  return s_script_pos < s_script_len;
}

void event_service_handle_event(PebbleEvent *e) {
  pbl_test_assert_lt(s_num_handled, MAX_EVENTS);
  s_handled[s_num_handled++] = *e;
}

// Main's work queue: the event work runs whenever it is submitted, as the queued events do.
static const struct pbl_workq_ops *s_workq_ops;
static struct pbl_work *s_event_work;
static bool s_event_work_submitted;
static int s_num_event_work_runs;

void pbl_workq_set_ops(struct pbl_workq *q, const struct pbl_workq_ops *ops) {
  pbl_test_assert_ptr_eq(q, &main_workq);
  s_workq_ops = ops;
}

void main_queue_set_work(struct pbl_workq *q, struct pbl_work *work) {
  pbl_test_assert_ptr_eq(q, &main_workq);
  s_event_work = work;
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  pbl_test_assert_ptr_eq(q, &main_workq);
  pbl_test_assert_ptr_eq(work, s_event_work);
  s_event_work_submitted = true;
  return true;
}

void pbl_workq_thread(void *arg) {
  struct pbl_workq *q = arg;
  pbl_test_assert_ptr_eq(q, &main_workq);
  // Queueing the first event submits the work.
  s_event_work_submitted = main_queue_pending();
  while (s_event_work_submitted) {
    s_event_work_submitted = false;
    s_workq_ops->wait(q, true);
    s_workq_ops->wait(q, false);
    s_event_work->fn(s_event_work);
    s_num_event_work_runs++;
    s_workq_ops->done(q);
  }
  // Leave the endless loop.
  pbl_test_panic();
  pbl_test_fail("event loop ran out of events");
}

struct pbl_wire_channel button_chan;
struct pbl_wire_channel touch_raw_chan;
struct pbl_wire_channel touch_gesture_chan;

// Wire subscribers of the event loop
#define MAX_SUBSCRIBERS 8
static struct pbl_wire_subscriber *s_subscribers[MAX_SUBSCRIBERS];
static size_t s_num_subscribers;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  for (size_t i = 0; i < s_num_subscribers; i++) {
    if (s_subscribers[i] == subscriber) {
      return;
    }
  }
  pbl_test_assert_lt(s_num_subscribers, MAX_SUBSCRIBERS);
  s_subscribers[s_num_subscribers++] = subscriber;
}

static void prv_publish(struct pbl_wire_channel *chan, void *data) {
  bool subscribed = false;
  for (size_t i = 0; i < s_num_subscribers; i++) {
    if (s_subscribers[i]->chan == chan) {
      s_subscribers[i]->fn(data, s_subscribers[i]->context);
      subscribed = true;
    }
  }
  pbl_test_assert(subscribed);
}

static void prv_run_events(const PebbleEvent *events, size_t num_events) {
  pbl_test_assert_le(num_events, MAX_EVENTS);
  if (num_events != 0U) {
    memcpy(s_script, events, num_events * sizeof(*events));
  }
  s_script_len = num_events;
  s_script_pos = 0;
  s_num_handled = 0;
  s_num_event_work_runs = 0;
  pbl_test_assert_panic(launcher_main_loop());
}

static void prv_run(PebbleEvent event) {
  prv_run_events(&event, 1);
}

// Buttons passed on to the tasks
static struct pbl_wire_domain s_app_domain;
static int s_num_buttons_published;
static struct button_event s_published_button;
static bool s_button_app_masked;

struct pbl_wire_domain *pebble_task_wire_domain(PebbleTask task) {
  return (task == PebbleTask_App) ? &s_app_domain : nullptr;
}

void pbl_wire_publish_except(struct pbl_wire_channel *chan, const struct pbl_wire_domain *except,
                             void *data) {
  pbl_test_assert(chan == &button_chan);
  s_num_buttons_published++;
  s_published_button = button_event_unpack(data);
  s_button_app_masked = (except == &s_app_domain);
}

static void prv_button(bool down, ButtonId button) {
  launcher_handle_button(button_event_pack((struct button_event){.id = button, .down = down}));
}

static void prv_touch(TouchEventType type, int16_t x, int16_t y) {
  const TouchEvent touch = {.type = type, .x = x, .y = y};
  prv_publish(&touch_raw_chan, touch_event_pack(&touch));
}

static void prv_gesture(GestureEventType type) {
  const GestureEvent gesture = {.type = type};
  prv_publish(&touch_gesture_chan, gesture_event_pack(&gesture));
}

// Touches passed on to the tasks
static TouchEvent s_delivered;
static bool s_delivered_app_masked;

static void prv_capture_delivery(const TouchEvent *event, bool app_masked) {
  s_delivered = *event;
  s_delivered_app_masked = app_masked;
}

static int s_callback_count;
static void *s_callback_data;

static void prv_callback(void *data) {
  s_callback_count++;
  s_callback_data = data;
}

PBL_TEST_SETUP(event_loop) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  stub_pebble_tasks_set_current(PebbleTask_Main);
  process_metadata_get_run_level_fake.return_val = ProcessAppRunLevelNormal;
  touch_service_is_globally_enabled_fake.return_val = true;
  touch_deliver_fake.custom_fake = prv_capture_delivery;
  s_app_framebuffer_size = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  s_uptime_ticks = 100000;
  // No default worker, unless a test asks for one.
  s_fw_fail_count = 2;
  s_num_core_dumps = 0;
  s_num_posted = 0;
  s_num_posted_isr = 0;
  s_num_buttons_published = 0;
  s_num_handled = 0;
  s_callback_count = 0;
  s_callback_data = nullptr;
}

PBL_TEST(event_loop, init_starts_services_and_worker) {
  s_fw_fail_count = 0;
  worker_manager_get_default_install_id_fake.return_val = 7;
  shell_prefs_get_language_resource_id_fake.return_val = 42;
  prv_run_events(nullptr, 0);

  pbl_test_assert_eq(process_manager_init_fake.call_count, 1);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_Normal);
  pbl_test_assert_eq(language_pack_set_resource_fake.arg0_val, 42);
  pbl_test_assert_eq(app_manager_start_first_app_fake.call_count, 1);
  pbl_test_assert_eq(light_button_pressed_fake.call_count, 1);
  pbl_test_assert_eq(light_button_released_fake.call_count, 1);
  pbl_test_assert_eq(process_manager_launch_process_fake.call_count, 1);
}

static ProcessLaunchConfig s_launch_config;

static void prv_capture_launch(const ProcessLaunchConfig *config) {
  s_launch_config = *config;
}

PBL_TEST(event_loop, init_launches_default_worker) {
  s_fw_fail_count = 0;
  worker_manager_get_default_install_id_fake.return_val = 7;
  process_manager_launch_process_fake.custom_fake = prv_capture_launch;
  prv_run_events(nullptr, 0);
  pbl_test_assert_eq(s_launch_config.id, 7);
  pbl_test_assert(s_launch_config.worker);
}

PBL_TEST(event_loop, init_skips_worker) {
  s_fw_fail_count = 0;
  // Launcher panic: bare minimum services and no worker.
  launcher_panic_get_current_error_fake.return_val = 1;
  prv_run_events(nullptr, 0);
  pbl_test_assert_eq(services_set_runlevel_fake.arg0_val, RunLevel_BareMinimum);
  pbl_test_assert_eq(process_manager_launch_process_fake.call_count, 0);
  launcher_panic_get_current_error_fake.return_val = 0;

  // A button held at boot.
  input_buttons_get_state_fake.return_val = 1;
  prv_run_events(nullptr, 0);
  pbl_test_assert_eq(process_manager_launch_process_fake.call_count, 0);
  input_buttons_get_state_fake.return_val = 0;

  // Two firmware start strikes.
  s_fw_fail_count = 2;
  prv_run_events(nullptr, 0);
  pbl_test_assert_eq(process_manager_launch_process_fake.call_count, 0);
}

PBL_TEST(event_loop, events_reach_service_and_cleanup) {
  const PebbleEvent events[] = {
    {.type = PEBBLE_NUM_EVENTS},
    {.type = PEBBLE_RENDER_READY_EVENT},
    {.type = PEBBLE_RENDER_READY_EVENT, .task_mask = 1 << PebbleTask_Main},
  };
  prv_run_events(events, PBL_ARRAY_SIZE(events));
  // One event per run. A run without an event is skipped, the masked event is not handled by
  // Main.
  pbl_test_assert_eq(s_num_event_work_runs, 3);
  pbl_test_assert_eq(s_num_handled, 2);
  pbl_test_assert_eq(event_cleanup_fake.call_count, 2);
  pbl_test_assert_eq(modal_manager_event_loop_upkeep_fake.call_count, 3);
  pbl_test_assert_eq(pbl_task_wdt_set_waiting_fake.call_count, 6);
  pbl_test_assert(!pbl_task_wdt_set_waiting_fake.arg0_val);
  pbl_test_assert_eq(compositor_app_render_ready_fake.call_count, 1);
  pbl_test_assert_eq(shell_event_loop_handle_event_fake.call_count, 1);
}

PBL_TEST(event_loop, callbacks) {
  pbl_test_assert(launcher_task_is_current_task());
  stub_pebble_tasks_set_current(PebbleTask_SysWorkq);
  pbl_test_assert(!launcher_task_is_current_task());

  int data;
  main_work_call(prv_callback, &data);
  pbl_test_assert_eq(s_num_posted, 1);
  pbl_test_assert_eq(s_posted[0].type, PEBBLE_CALLBACK_EVENT);

  prv_run(s_posted[0]);
  pbl_test_assert_eq(s_callback_count, 1);
  pbl_test_assert_ptr_eq(s_callback_data, &data);

  // From an interrupt
  s_in_isr = true;
  main_work_call(prv_callback, nullptr);
  s_in_isr = false;
  pbl_test_assert_eq(s_num_posted, 1);
  pbl_test_assert_eq(s_num_posted_isr, 1);
  prv_run(s_posted_isr);
  pbl_test_assert_eq(s_callback_count, 2);
  pbl_test_assert_ptr_eq(s_callback_data, nullptr);
}

static uint8_t s_copied[4];

static void prv_copy_callback(void *data) {
  s_callback_count++;
  memcpy(s_copied, data, sizeof(s_copied));
}

PBL_TEST(event_loop, call_with_copy) {
  uint8_t data[] = {1, 2, 3, 4};
  main_work_call_copy(prv_copy_callback, data, sizeof(data));
  // Main gets its own copy
  memset(data, 0, sizeof(data));
  pbl_test_assert_eq(s_num_posted, 1);
  prv_run(s_posted[0]);
  pbl_test_assert_eq(s_callback_count, 1);
  const uint8_t expected[] = {1, 2, 3, 4};
  pbl_test_assert_mem_eq(s_copied, expected, sizeof(expected));
}

PBL_TEST(event_loop, button_on_watchface) {
  app_manager_is_watchface_running_fake.return_val = true;
  prv_button(true, BUTTON_ID_SELECT);
  pbl_test_assert_eq(light_button_pressed_fake.call_count, 1);
  pbl_test_assert_eq(touch_session_arm_fake.arg0_val, TouchSessionArmSource_Button);
  pbl_test_assert_eq(app_idle_timeout_refresh_fake.call_count, 1);
  pbl_test_assert_eq(watchface_handle_button_fake.call_count, 1);
  pbl_test_assert_eq(watchface_handle_button_fake.arg0_val, BUTTON_ID_SELECT);
  pbl_test_assert(watchface_handle_button_fake.arg1_val);
  pbl_test_assert(s_button_app_masked);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 0);

  prv_button(false, BUTTON_ID_SELECT);
  pbl_test_assert_eq(light_button_released_fake.call_count, 1);
  pbl_test_assert_eq(watchface_handle_button_fake.call_count, 2);
  pbl_test_assert(!watchface_handle_button_fake.arg1_val);
  pbl_test_assert_eq(pbl_delayed_work_cancel_fake.call_count, 0);
}

PBL_TEST(event_loop, button_to_app) {
  prv_button(true, BUTTON_ID_UP);
  pbl_test_assert_eq(watchface_handle_button_fake.call_count, 0);
  pbl_test_assert_eq(s_num_buttons_published, 1);
  pbl_test_assert_eq(s_published_button.id, BUTTON_ID_UP);
  pbl_test_assert(s_published_button.down);
  pbl_test_assert(!s_button_app_masked);
}

PBL_TEST(event_loop, button_masked_while_animating_or_modal) {
  compositor_is_animating_fake.return_val = true;
  prv_button(true, BUTTON_ID_UP);
  pbl_test_assert(s_button_app_masked);
  pbl_test_assert_eq(modal_manager_handle_button_fake.call_count, 0);
  compositor_is_animating_fake.return_val = false;

  modal_manager_get_enabled_fake.return_val = true;
  prv_button(true, BUTTON_ID_UP);
  pbl_test_assert(s_button_app_masked);
  pbl_test_assert_eq(modal_manager_handle_button_fake.call_count, 1);

  // An unfocused modal leaves buttons to the app.
  modal_manager_get_properties_fake.return_val = ModalProperty_Unfocused;
  prv_button(true, BUTTON_ID_UP);
  pbl_test_assert(!s_button_app_masked);
  pbl_test_assert_eq(modal_manager_handle_button_fake.call_count, 1);
}

PBL_TEST(event_loop, back_hold_force_quits) {
  prv_button(true, BUTTON_ID_BACK);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_delayed_work_reschedule_fake.arg0_val, &pbl_sys_workq_high);
  struct pbl_delayed_work *dwork = pbl_delayed_work_reschedule_fake.arg1_val;

  // The timer posts a callback to Main, which quits the app.
  dwork->work.fn(&dwork->work);
  pbl_test_assert_eq(s_num_posted, 1);
  prv_run(s_posted[0]);
  pbl_test_assert_eq(app_manager_force_quit_to_launcher_fake.call_count, 1);

  // Not in low power or during a factory reset.
  low_power_is_active_fake.return_val = true;
  prv_run(s_posted[0]);
  low_power_is_active_fake.return_val = false;
  factory_reset_ongoing_fake.return_val = true;
  prv_run(s_posted[0]);
  pbl_test_assert_eq(app_manager_force_quit_to_launcher_fake.call_count, 1);
}

PBL_TEST(event_loop, back_release_cancels_force_quit) {
  prv_button(true, BUTTON_ID_BACK);
  struct pbl_delayed_work *dwork = pbl_delayed_work_reschedule_fake.arg1_val;
  dwork->work.fn(&dwork->work);

  // Released before Main got to the callback.
  prv_button(false, BUTTON_ID_BACK);
  pbl_test_assert_eq(pbl_delayed_work_cancel_fake.call_count, 1);
  prv_run(s_posted[0]);
  pbl_test_assert_eq(app_manager_force_quit_to_launcher_fake.call_count, 0);
}

PBL_TEST(event_loop, back_no_force_quit_for_system_run_levels) {
  process_metadata_get_run_level_fake.return_val = ProcessAppRunLevelSystem;
  prv_button(true, BUTTON_ID_BACK);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 0);
}

PBL_TEST(event_loop, back_quickpresses_core_dump) {
  // Not allowed by the settings.
  for (int i = 0; i < 10; i++) {
    prv_button(true, BUTTON_ID_BACK);
  }
  pbl_test_assert_eq(s_num_buttons_published, 10);
  pbl_test_assert_eq(s_num_core_dumps, 0);

  // Too slow: every press starts over.
  shell_prefs_can_coredump_on_request_fake.return_val = true;
  for (int i = 0; i < 10; i++) {
    s_uptime_ticks += 1000;
    prv_button(true, BUTTON_ID_BACK);
  }
  pbl_test_assert_eq(s_num_core_dumps, 0);

  s_uptime_ticks += 1000;
  for (int i = 0; i < 9; i++) {
    prv_button(true, BUTTON_ID_BACK);
  }
  pbl_test_assert_panic(prv_button(true, BUTTON_ID_BACK));
  pbl_test_assert_eq(s_num_core_dumps, 1);
  pbl_test_assert_eq(s_num_buttons_published, 29);
}

PBL_TEST(event_loop, battery_connection) {
  prv_run_events(nullptr, 0);

  battery_is_usb_connected_fake.return_val = true;
  prv_publish(&battery_connection_chan, nullptr);
  pbl_test_assert(battery_state_handle_connection_event_fake.arg0_val);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 1);
  pbl_test_assert_eq(stationary_handle_battery_connection_change_event_fake.call_count, 1);

  battery_is_usb_connected_fake.return_val = false;
  prv_publish(&battery_connection_chan, nullptr);
  pbl_test_assert(!battery_state_handle_connection_event_fake.arg0_val);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 1);
}

PBL_TEST(event_loop, popups_blocked) {
  launcher_block_popups(true);
  pbl_test_assert(launcher_popups_are_blocked());
  launcher_block_popups(true);
  launcher_block_popups(false);
  pbl_test_assert(launcher_popups_are_blocked());

  launcher_block_popups(false);
  pbl_test_assert(!launcher_popups_are_blocked());
  pbl_test_assert_panic(launcher_block_popups(false));
}

PBL_TEST(event_loop, shake_backlight) {
  prv_run_events(nullptr, 0);
  prv_publish(&accel_motion_backlight_chan, nullptr);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 0);

  backlight_is_motion_enabled_fake.return_val = true;
  prv_publish(&accel_motion_backlight_chan, nullptr);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 1);

  // Do not disturb suppresses it unless allowed.
  do_not_disturb_is_active_fake.return_val = true;
  prv_publish(&accel_motion_backlight_chan, nullptr);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 1);
  alerts_preferences_dnd_get_motion_backlight_fake.return_val = true;
  prv_publish(&accel_motion_backlight_chan, nullptr);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 2);
}

PBL_TEST(event_loop, gesture_wake) {
  prv_run_events(nullptr, 0);
  prv_gesture(GestureEvent_Tap);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 0);

  backlight_get_touch_wake_fake.return_val = BacklightTouchWake_Tap;
  prv_gesture(GestureEvent_Tap);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 1);
  pbl_test_assert_eq(touch_session_arm_fake.arg0_val, TouchSessionArmSource_WakeGesture);
  prv_gesture(GestureEvent_DoubleTap);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 2);

  backlight_get_touch_wake_fake.return_val = BacklightTouchWake_DoubleTap;
  prv_gesture(GestureEvent_Tap);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 2);
  prv_gesture(GestureEvent_DoubleTap);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 3);

  // Do not disturb keeps the light off but still arms touch.
  do_not_disturb_is_active_fake.return_val = true;
  prv_gesture(GestureEvent_DoubleTap);
  pbl_test_assert_eq(light_enable_interaction_fake.call_count, 3);
  pbl_test_assert_eq(touch_session_arm_fake.call_count, 4);
}

PBL_TEST(event_loop, palm_turns_light_off) {
  prv_run_events(nullptr, 0);
  prv_gesture(GestureEvent_Palm);
  pbl_test_assert_eq(light_touch_up_fake.call_count, 1);
  pbl_test_assert_eq(light_enable_fake.call_count, 1);
  pbl_test_assert(!light_enable_fake.arg0_val);
  pbl_test_assert_eq(touch_session_reset_fake.call_count, 1);
}

static TouchEvent s_stamped;
static TouchWakeGateResult s_gate;

static void prv_capture_stamp(TouchEvent *touch, TouchWakeGateResult gate) {
  s_stamped = *touch;
  s_gate = gate;
}

PBL_TEST(event_loop, touch_unarmed) {
  prv_run_events(nullptr, 0);
  touch_wake_gate_stamp_fake.custom_fake = prv_capture_stamp;
  touch_nav_enabled_fake.return_val = true;
  app_manager_is_watchface_running_fake.return_val = true;

  prv_touch(TouchEvent_Touchdown, 10, 20);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 0);
  pbl_test_assert(s_gate.latch);
  pbl_test_assert_eq(app_idle_timeout_touch_down_fake.call_count, 1);
  // A motionless contact does not extend the session.
  prv_touch(TouchEvent_Liftoff, 10, 20);
  pbl_test_assert_eq(light_touch_up_fake.call_count, 1);
  pbl_test_assert_eq(touch_session_extend_fake.call_count, 0);
  pbl_test_assert_eq(app_idle_timeout_touch_up_fake.call_count, 1);
}

PBL_TEST(event_loop, touch_armed_drives_light) {
  prv_run_events(nullptr, 0);
  touch_wake_gate_stamp_fake.custom_fake = prv_capture_stamp;
  touch_session_is_active_fake.return_val = true;
  touch_nav_enabled_fake.return_val = true;
  app_manager_is_watchface_running_fake.return_val = true;

  prv_touch(TouchEvent_Touchdown, 10, 20);
  prv_touch(TouchEvent_PositionUpdate, 15, 25);
  prv_touch(TouchEvent_Liftoff, 15, 25);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 1);
  pbl_test_assert(!s_gate.latch);
  pbl_test_assert_eq(light_touch_moved_fake.call_count, 1);
  pbl_test_assert_eq(touch_session_extend_fake.call_count, 2);
  pbl_test_assert_eq(light_touch_up_fake.call_count, 1);
  // Watchface coordinates are not mapped.
  pbl_test_assert_eq(s_stamped.x, 15);
  pbl_test_assert_eq(s_stamped.y, 25);
  pbl_test_assert_eq(s_delivered.x, 15);
  pbl_test_assert(!s_delivered_app_masked);
}

PBL_TEST(event_loop, touch_light_needs_consumer) {
  prv_run_events(nullptr, 0);
  touch_session_is_active_fake.return_val = true;

  // Nothing consumes the touch.
  prv_touch(TouchEvent_Touchdown, 0, 0);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 0);

  touch_app_nav_active_fake.return_val = true;
  prv_touch(TouchEvent_Touchdown, 0, 0);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 1);
  touch_app_nav_active_fake.return_val = false;

  touch_has_app_subscribers_fake.return_val = true;
  prv_touch(TouchEvent_Touchdown, 0, 0);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 2);

  // Do not disturb, or touch disabled globally.
  do_not_disturb_is_active_fake.return_val = true;
  prv_touch(TouchEvent_Touchdown, 0, 0);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 2);
  alerts_preferences_dnd_get_touch_backlight_fake.return_val = true;
  prv_touch(TouchEvent_Touchdown, 0, 0);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 3);
  touch_service_is_globally_enabled_fake.return_val = false;
  prv_touch(TouchEvent_Touchdown, 0, 0);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 3);
}

PBL_TEST(event_loop, touch_modal_masks_app) {
  prv_run_events(nullptr, 0);
  touch_wake_gate_stamp_fake.custom_fake = prv_capture_stamp;
  touch_session_is_active_fake.return_val = true;
  touch_nav_enabled_fake.return_val = true;
  modal_manager_get_enabled_fake.return_val = true;
  s_app_framebuffer_size = GSize(144, 168);

  prv_touch(TouchEvent_Touchdown, 3, 4);
  pbl_test_assert_eq(light_touch_down_fake.call_count, 1);
  pbl_test_assert(s_delivered_app_masked);
  // Over a modal, coordinates stay in screen space.
  pbl_test_assert_eq(s_stamped.x, 3);

  modal_manager_get_enabled_fake.return_val = false;
  compositor_is_animating_fake.return_val = true;
  prv_touch(TouchEvent_Touchdown, 3, 4);
  pbl_test_assert(s_delivered_app_masked);
}

PBL_TEST(event_loop, touch_mapped_to_app_framebuffer) {
  prv_run_events(nullptr, 0);
  const int16_t left = (PBL_DISPLAY_WIDTH - 144) / 2;
  const int16_t top = (PBL_DISPLAY_HEIGHT - 168) / 2;
  s_app_framebuffer_size = GSize(144, 168);

  prv_touch(TouchEvent_Touchdown, left + 10, top + 20);
  pbl_test_assert_eq(s_delivered.x, 10);
  pbl_test_assert_eq(s_delivered.y, 20);

  // Outside the centred app frame, clamped.
  prv_touch(TouchEvent_Touchdown, 0, PBL_DISPLAY_HEIGHT - 1);
  pbl_test_assert_eq(s_delivered.x, 0);
  pbl_test_assert_eq(s_delivered.y, 167);

  // A scaled app frame stretches to the screen.
  shell_prefs_get_legacy_app_render_mode_fake.return_val = LegacyAppRenderMode_ScalingNearest;
  s_scaled_app_frame = GRect(0, 0, 288, 336);
  prv_touch(TouchEvent_Touchdown, 100, 200);
  pbl_test_assert_eq(s_scaled_app_size.w, 144);
  pbl_test_assert_eq(s_delivered.x, 50);
  pbl_test_assert_eq(s_delivered.y, 100);

  // An empty frame leaves the coordinates alone.
  s_scaled_app_frame = GRectZero;
  prv_touch(TouchEvent_Touchdown, 100, 200);
  pbl_test_assert_eq(s_delivered.x, 100);

  // So does an unknown app framebuffer size.
  s_app_framebuffer_size = GSize(0, 0);
  prv_touch(TouchEvent_Touchdown, 100, 200);
  pbl_test_assert_eq(s_delivered.x, 100);
}

PBL_TEST(event_loop, kill_and_subscription) {
  prv_run((PebbleEvent){
    .type = PEBBLE_PROCESS_KILL_EVENT,
    .kill = {.task = PebbleTask_Worker, .gracefully = true}
  });
  pbl_test_assert_eq(process_manager_handle_kill_event_fake.call_count, 1);
  pbl_test_assert_eq(process_manager_handle_kill_event_fake.arg0_val->task, PebbleTask_Worker);
  pbl_test_assert(process_manager_handle_kill_event_fake.arg0_val->gracefully);

  prv_run((PebbleEvent){
    .type = PEBBLE_SUBSCRIPTION_EVENT,
    .subscription.event_type = PEBBLE_CALLBACK_EVENT
  });
  pbl_test_assert_eq(event_service_handle_subscription_fake.call_count, 1);
}

static int s_outbox_calls;

static void prv_outbox_callback(void *data) {
  s_outbox_calls++;
}

PBL_TEST(event_loop, app_outbox_message) {
  prv_run((PebbleEvent){
    .type = PEBBLE_APP_OUTBOX_MSG_EVENT,
    .app_outbox_msg.callback = prv_outbox_callback
  });
  pbl_test_assert_eq(s_outbox_calls, 1);
}

PBL_TEST(event_loop, extended_events_skipped_in_launcher_panic) {
  s_outbox_calls = 0;
  launcher_panic_get_current_error_fake.return_val = 1;
  prv_run((PebbleEvent){
    .type = PEBBLE_APP_OUTBOX_MSG_EVENT,
    .app_outbox_msg.callback = prv_outbox_callback
  });
  pbl_test_assert_eq(s_outbox_calls, 0);
  pbl_test_assert_eq(shell_event_loop_handle_event_fake.call_count, 1);
}

static const Uuid *s_sent_uuid;

static void prv_capture_run_state(const Uuid *uuid, AppState state) {
  s_sent_uuid = uuid;
}

PBL_TEST(event_loop, comm_session) {
  app_run_state_send_update_fake.custom_fake = prv_capture_run_state;
  prv_run_events(nullptr, 0);
  prv_publish(&comm_session_chan,
              comm_session_event_pack((PebbleCommSessionEvent){.is_open = true}));
  pbl_test_assert_eq(debounced_connection_service_handle_event_fake.call_count, 1);
  pbl_test_assert_eq(put_bytes_handle_comm_session_event_fake.call_count, 1);
  pbl_test_assert_eq(app_run_state_send_update_fake.call_count, 0);

  // The phone app learns which app is running.
  prv_publish(
      &comm_session_chan,
      comm_session_event_pack((PebbleCommSessionEvent){.is_open = true, .is_system = true}));
  pbl_test_assert_eq(app_run_state_send_update_fake.call_count, 1);
  pbl_test_assert(uuid_equal(s_sent_uuid, &s_app_md.uuid));
  pbl_test_assert_eq(app_run_state_send_update_fake.arg1_val, RUNNING);

  // Not in launcher panic
  launcher_panic_get_current_error_fake.return_val = 1;
  prv_publish(
      &comm_session_chan,
      comm_session_event_pack((PebbleCommSessionEvent){.is_open = true, .is_system = true}));
  pbl_test_assert_eq(debounced_connection_service_handle_event_fake.call_count, 2);
  pbl_test_assert_eq(app_run_state_send_update_fake.call_count, 1);
}

PBL_TEST(event_loop, unhandled_event) {
  prv_run((PebbleEvent){.type = PEBBLE_PROCESS_DEINIT_EVENT});
  pbl_test_assert_eq(s_num_handled, 1);
  pbl_test_assert_eq(shell_event_loop_handle_event_fake.call_count, 1);
}
