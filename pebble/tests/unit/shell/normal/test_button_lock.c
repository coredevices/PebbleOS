/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>

#include <applib/ui/dialogs/dialog.h>
#include <applib/ui/dialogs/simple_dialog.h>
#include <core/events.h>
#include <pbl_test.h>
#include <pebble/services/battery/battery_state.h>
#include <resource/resource_ids.auto.h>
#include <shell/normal/button_lock.h>
#include <shell/normal/quick_launch.h>
#include <shell/prefs.h>
#include <shell/system_app_ids.auto.h>
#include <ui/modals/modal_manager.h>

// Stubs
///////////////////////////////////////////////////////////////////////////////
#include <fake_work.h>
#include <stubs_logging.h>

// Fakes
///////////////////////////////////////////////////////////////////////////////

static uint32_t s_pref_hold_ms;

uint32_t shell_prefs_get_button_lock_hold_ms(void) {
  return s_pref_hold_ms;
}

static ButtonLockCombo s_pref_combo;

ButtonLockCombo shell_prefs_get_button_lock_combo(void) {
  return s_pref_combo;
}

static uint32_t s_pref_auto_ms;
static bool s_pref_auto_paused;
static ButtonLockAutoScope s_pref_auto_scope;
static bool s_pref_auto_not_charging;

uint32_t shell_prefs_get_button_lock_auto_ms(void) {
  return s_pref_auto_ms;
}

bool shell_prefs_get_button_lock_auto_paused(void) {
  return s_pref_auto_paused;
}

ButtonLockAutoScope shell_prefs_get_button_lock_auto_scope(void) {
  return s_pref_auto_scope;
}

bool shell_prefs_get_button_lock_auto_not_charging(void) {
  return s_pref_auto_not_charging;
}

static bool s_is_plugged;

BatteryChargeState battery_get_charge_state(void) {
  return (BatteryChargeState){.is_plugged = s_is_plugged};
}

static bool s_workout_ongoing;

bool workout_service_is_workout_ongoing(void) {
  return s_workout_ongoing;
}

//! Quick Launch bindings: the app bound to each hold gesture and combo, and
//! whether that slot is enabled.
static AppInstallId s_ql_hold_app[NUM_BUTTONS];
static bool s_ql_hold_enabled[NUM_BUTTONS];
static AppInstallId s_ql_back_up_app;
static bool s_ql_back_up_enabled;
static AppInstallId s_ql_up_down_app;
static bool s_ql_up_down_enabled;

bool quick_launch_is_enabled(ButtonId button) {
  return s_ql_hold_enabled[button];
}

AppInstallId quick_launch_get_app(ButtonId button) {
  return s_ql_hold_app[button];
}

bool quick_launch_combo_back_up_is_enabled(void) {
  return s_ql_back_up_enabled;
}

AppInstallId quick_launch_combo_back_up_get_app(void) {
  return s_ql_back_up_app;
}

bool quick_launch_combo_up_down_is_enabled(void) {
  return s_ql_up_down_enabled;
}

AppInstallId quick_launch_combo_up_down_get_app(void) {
  return s_ql_up_down_app;
}

static bool s_modal_enabled;
static ModalProperty s_modal_properties = ModalPropertyDefault;

bool modal_manager_get_enabled(void) {
  return s_modal_enabled;
}

ModalProperty modal_manager_get_properties(void) {
  return s_modal_properties;
}

static ModalPriority s_modal_top_focused_priority = ModalPriorityInvalid;

ModalPriority modal_manager_get_top_focused_priority(void) {
  return s_modal_enabled ? s_modal_top_focused_priority : ModalPriorityInvalid;
}

static bool s_watchface_running;

bool app_manager_is_watchface_running(void) {
  return s_watchface_running;
}

static int s_num_cancel_force_quit_calls;

void launcher_cancel_force_quit(void) {
  s_num_cancel_force_quit_calls++;
}

static int s_num_watchface_reset_calls;

void watchface_reset_click_manager(void) {
  s_num_watchface_reset_calls++;
}

static CallbackEventCallback s_kernel_cb;
static void *s_kernel_cb_data;

void launcher_task_add_callback(CallbackEventCallback callback, void *data) {
  s_kernel_cb = callback;
  s_kernel_cb_data = data;
}

static bool s_touch_enabled = true;
static bool s_touch_pref_enabled = true;

void touch_service_set_globally_enabled(bool enabled) {
  s_touch_enabled = enabled;
}

bool touch_is_globally_enabled(void) {
  return s_touch_pref_enabled;
}

static int s_num_short_pulses;
static int s_num_double_pulses;

void vibes_short_pulse(void) {
  s_num_short_pulses++;
}

void vibes_double_pulse(void) {
  s_num_double_pulses++;
}

static int s_num_dialogs_created;
static int s_num_dialogs_popped;
static SimpleDialog s_dialog_storage;
static DialogCallbacks s_dialog_callbacks;
static const char *s_last_dialog_text;

SimpleDialog *simple_dialog_create(const char *dialog_name) {
  s_num_dialogs_created++;
  return &s_dialog_storage;
}

Dialog *simple_dialog_get_dialog(SimpleDialog *simple_dialog) {
  return &simple_dialog->dialog;
}

void dialog_set_text(Dialog *dialog, const char *text) {
  s_last_dialog_text = text;
}

void dialog_set_icon(Dialog *dialog, uint32_t icon_id) {
}

void dialog_set_timeout(Dialog *dialog, uint32_t timeout) {
}

void dialog_set_callbacks(Dialog *dialog, const DialogCallbacks *callbacks,
                          void *callback_context) {
  s_dialog_callbacks = *callbacks;
}

void simple_dialog_push(SimpleDialog *simple_dialog, WindowStack *window_stack) {
}

void dialog_pop(Dialog *dialog) {
  s_num_dialogs_popped++;
}

static ModalPriority s_last_dialog_priority;

WindowStack *modal_manager_get_window_stack(ModalPriority priority) {
  s_last_dialog_priority = priority;
  return nullptr;
}

const char *pbl_i18n_get(const char *string, const void *owner) {
  return string;
}

void pbl_i18n_free(const char *string, const void *owner) {
}

// Helpers
///////////////////////////////////////////////////////////////////////////////

extern struct pbl_delayed_work s_hold_timer;
extern struct pbl_delayed_work s_auto_timer;

static bool prv_press(ButtonId id) {
  PebbleEvent e = {
    .type = PEBBLE_BUTTON_DOWN_EVENT,
    .button.button_id = id,
  };
  return button_lock_handle_button_event(&e);
}

static bool prv_release(ButtonId id) {
  PebbleEvent e = {
    .type = PEBBLE_BUTTON_UP_EVENT,
    .button.button_id = id,
  };
  return button_lock_handle_button_event(&e);
}

static void prv_bind_hold(ButtonId id) {
  s_ql_hold_app[id] = APP_ID_BUTTON_LOCK_TOGGLE;
  s_ql_hold_enabled[id] = true;
}

static void prv_unbind_all(void) {
  for (ButtonId id = 0; id < NUM_BUTTONS; id++) {
    s_ql_hold_app[id] = INSTALL_ID_INVALID;
    s_ql_hold_enabled[id] = false;
  }
  s_ql_back_up_app = INSTALL_ID_INVALID;
  s_ql_back_up_enabled = false;
  s_ql_up_down_app = INSTALL_ID_INVALID;
  s_ql_up_down_enabled = false;
}

static void prv_invoke_kernel_cb(void) {
  pbl_test_assert(s_kernel_cb != nullptr);
  CallbackEventCallback cb = s_kernel_cb;
  s_kernel_cb = nullptr;
  cb(s_kernel_cb_data);
}

//! Fire the hold timer and run the posted Main callback.
static void prv_complete_hold(void) {
  pbl_test_assert(fake_work_is_scheduled(&s_hold_timer));
  fake_work_fire(&s_hold_timer);
  prv_invoke_kernel_cb();
}

//! A button press and release, which is all auto-lock needs to see to restart.
static void prv_activity(void) {
  prv_press(BUTTON_ID_UP);
  prv_release(BUTTON_ID_UP);
}

//! Let the idle timer expire and run the posted Main callback.
static void prv_expire_auto_lock(void) {
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));
  fake_work_fire(&s_auto_timer);
  prv_invoke_kernel_cb();
}

//! Hold Select, the gesture the tests bind by default, until the lock toggles.
static void prv_unlock(void) {
  prv_press(BUTTON_ID_SELECT);
  prv_complete_hold();
  prv_release(BUTTON_ID_SELECT);
}

// Tests
///////////////////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(button_lock) {
  s_pref_hold_ms = 2000;
  s_pref_combo = ButtonLockComboOff;
  s_pref_auto_ms = 0;
  s_pref_auto_paused = false;
  s_pref_auto_scope = ButtonLockAutoScopeBoth;
  s_pref_auto_not_charging = true;
  s_is_plugged = false;
  s_workout_ongoing = false;
  prv_unbind_all();
  prv_bind_hold(BUTTON_ID_SELECT);
  s_modal_enabled = false;
  s_modal_properties = ModalPropertyDefault;

  // Unwind state a previous test may have left behind.
  for (ButtonId id = 0; id < NUM_BUTTONS; id++) {
    prv_release(id);
  }
  if (button_lock_is_locked()) {
    prv_unlock();
  }

  s_watchface_running = true;
  s_num_cancel_force_quit_calls = 0;
  s_num_watchface_reset_calls = 0;
  s_kernel_cb = nullptr;
  s_touch_enabled = true;
  s_touch_pref_enabled = true;
  s_num_short_pulses = 0;
  s_num_double_pulses = 0;
  s_num_dialogs_created = 0;
  s_num_dialogs_popped = 0;
  s_last_dialog_text = nullptr;
  s_last_dialog_priority = ModalPriorityInvalid;
  s_modal_top_focused_priority = ModalPriorityInvalid;
}

PBL_TEST_TEARDOWN(button_lock) {
}

PBL_TEST(button_lock, engage_locks) {
  button_lock_engage();

  pbl_test_assert(button_lock_is_locked());
  pbl_test_assert_eq(s_num_short_pulses, 1);
  pbl_test_assert(!s_touch_enabled);
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Locked");
  // Popups must outrank notifications/calls, but stay below pairing/alarms.
  pbl_test_assert_eq(s_last_dialog_priority, ModalPriorityAlert);
}

PBL_TEST(button_lock, engage_without_unlock_gesture_is_refused) {
  prv_unbind_all();
  button_lock_engage();
  pbl_test_assert(!button_lock_is_locked());

  // A disabled slot still bound to the action does not count either.
  s_ql_hold_app[BUTTON_ID_SELECT] = APP_ID_BUTTON_LOCK_TOGGLE;
  button_lock_engage();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert_eq(s_num_short_pulses, 0);
}

PBL_TEST(button_lock, unlocked_input_passes_through) {
  const int num_timer_starts_before = s_fake_work_num_arm_calls;

  // Locking is the watchface's job, the bound gesture is left alone here.
  pbl_test_assert(!prv_press(BUTTON_ID_SELECT));
  pbl_test_assert(!prv_release(BUTTON_ID_SELECT));
  pbl_test_assert(!prv_press(BUTTON_ID_BACK));
  pbl_test_assert(!prv_press(BUTTON_ID_DOWN));
  pbl_test_assert(!prv_release(BUTTON_ID_BACK));
  pbl_test_assert(!prv_release(BUTTON_ID_DOWN));
  pbl_test_assert_eq(s_fake_work_num_arm_calls, num_timer_starts_before);
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, unlock_by_holding_the_bound_button) {
  button_lock_engage();

  pbl_test_assert(prv_press(BUTTON_ID_SELECT));
  pbl_test_assert(fake_work_is_scheduled(&s_hold_timer));
  pbl_test_assert_eq(fake_work_timeout_ms(&s_hold_timer), 2000);
  prv_complete_hold();

  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert_eq(s_num_double_pulses, 1);
  pbl_test_assert(s_touch_enabled);
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Unlocked");
  pbl_test_assert_eq(s_last_dialog_priority, ModalPriorityAlert);

  // The DOWN was swallowed, so its UP must be too.
  pbl_test_assert(prv_release(BUTTON_ID_SELECT));
}

PBL_TEST(button_lock, configurable_hold_duration) {
  s_pref_hold_ms = 5000;
  button_lock_engage();

  prv_press(BUTTON_ID_SELECT);
  pbl_test_assert_eq(fake_work_timeout_ms(&s_hold_timer), 5000);
  prv_release(BUTTON_ID_SELECT);
}

PBL_TEST(button_lock, release_before_timeout_aborts) {
  button_lock_engage();

  prv_press(BUTTON_ID_SELECT);
  pbl_test_assert(prv_release(BUTTON_ID_SELECT));
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, other_button_cancels_pending) {
  button_lock_engage();

  prv_press(BUTTON_ID_SELECT);
  pbl_test_assert(prv_press(BUTTON_ID_UP));
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));

  prv_release(BUTTON_ID_UP);
  prv_release(BUTTON_ID_SELECT);
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, gesture_held_at_engage_does_not_unlock) {
  // The watchface engages the lock while the Quick Launch hold is still down.
  pbl_test_assert(!prv_press(BUTTON_ID_SELECT));
  button_lock_engage();
  pbl_test_assert(button_lock_is_locked());
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));

  // Its DOWN reached the watchface, so its UP must too.
  pbl_test_assert(!prv_release(BUTTON_ID_SELECT));
  pbl_test_assert(button_lock_is_locked());

  // A fresh hold after the release does count.
  prv_press(BUTTON_ID_SELECT);
  pbl_test_assert(fake_work_is_scheduled(&s_hold_timer));
  prv_release(BUTTON_ID_SELECT);
}

PBL_TEST(button_lock, each_hold_slot_unlocks) {
  for (ButtonId id = 0; id < NUM_BUTTONS; id++) {
    prv_unbind_all();
    prv_bind_hold(id);
    button_lock_engage();
    pbl_test_assert(button_lock_is_locked());

    prv_press(id);
    prv_complete_hold();
    prv_release(id);
    pbl_test_assert(!button_lock_is_locked());
  }
}

PBL_TEST(button_lock, combo_slot_unlocks) {
  prv_unbind_all();
  s_ql_back_up_app = APP_ID_BUTTON_LOCK_TOGGLE;
  s_ql_back_up_enabled = true;
  button_lock_engage();

  // Back alone is not the gesture.
  prv_press(BUTTON_ID_BACK);
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));
  prv_press(BUTTON_ID_UP);
  prv_complete_hold();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert(prv_release(BUTTON_ID_BACK));
  pbl_test_assert(prv_release(BUTTON_ID_UP));

  prv_unbind_all();
  s_ql_up_down_app = APP_ID_BUTTON_LOCK_TOGGLE;
  s_ql_up_down_enabled = true;
  button_lock_engage();
  prv_press(BUTTON_ID_UP);
  prv_press(BUTTON_ID_DOWN);
  prv_complete_hold();
  prv_release(BUTTON_ID_UP);
  prv_release(BUTTON_ID_DOWN);
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, changing_gesture_restarts_the_hold) {
  prv_unbind_all();
  prv_bind_hold(BUTTON_ID_UP);
  s_ql_up_down_app = APP_ID_BUTTON_LOCK_TOGGLE;
  s_ql_up_down_enabled = true;
  button_lock_engage();

  // The Up hold's timer fires, but Down joins before Main runs the
  // posted callback: the outdated toggle must be dropped.
  prv_press(BUTTON_ID_UP);
  fake_work_fire(&s_hold_timer);
  prv_press(BUTTON_ID_DOWN);
  pbl_test_assert(fake_work_is_scheduled(&s_hold_timer));
  prv_invoke_kernel_cb();
  pbl_test_assert(button_lock_is_locked());

  prv_complete_hold();
  pbl_test_assert(!button_lock_is_locked());
  prv_release(BUTTON_ID_UP);
  prv_release(BUTTON_ID_DOWN);
}

PBL_TEST(button_lock, locked_swallows_input_and_hints) {
  button_lock_engage();

  s_num_dialogs_created = 0;
  pbl_test_assert(prv_press(BUTTON_ID_UP));
  pbl_test_assert(prv_release(BUTTON_ID_UP));
  pbl_test_assert_eq(s_num_dialogs_created, 1);
  pbl_test_assert_str_eq(s_last_dialog_text, "Hold Center to unlock");

  // Hint popup is not re-created while still on screen.
  pbl_test_assert(prv_press(BUTTON_ID_DOWN));
  pbl_test_assert(prv_release(BUTTON_ID_DOWN));
  pbl_test_assert_eq(s_num_dialogs_created, 1);

  // Once it unloaded, another press shows it again.
  s_dialog_callbacks.unload(nullptr);
  pbl_test_assert(prv_press(BUTTON_ID_DOWN));
  pbl_test_assert(prv_release(BUTTON_ID_DOWN));
  pbl_test_assert_eq(s_num_dialogs_created, 2);
}

PBL_TEST(button_lock, hint_names_the_first_bound_gesture) {
  prv_unbind_all();
  s_ql_up_down_app = APP_ID_BUTTON_LOCK_TOGGLE;
  s_ql_up_down_enabled = true;
  s_ql_back_up_app = APP_ID_BUTTON_LOCK_TOGGLE;
  s_ql_back_up_enabled = true;
  button_lock_engage();

  prv_press(BUTTON_ID_SELECT);
  prv_release(BUTTON_ID_SELECT);
  pbl_test_assert_str_eq(s_last_dialog_text, "Hold Back + Up to unlock");

  // Hold gestures come first.
  prv_bind_hold(BUTTON_ID_BACK);
  s_dialog_callbacks.unload(nullptr);
  prv_press(BUTTON_ID_SELECT);
  prv_release(BUTTON_ID_SELECT);
  pbl_test_assert_str_eq(s_last_dialog_text, "Hold Back to unlock");
}

PBL_TEST(button_lock, hint_rises_above_an_interrupting_modal) {
  button_lock_engage();

  // An alarm would render over a hint pushed at ModalPriorityAlert, so the hint
  // goes onto the alarm's own stack instead.
  s_modal_enabled = true;
  s_modal_properties = ModalProperty_Exists;
  s_modal_top_focused_priority = ModalPriorityAlarm;

  pbl_test_assert(prv_press(BUTTON_ID_UP));
  pbl_test_assert(prv_release(BUTTON_ID_UP));
  pbl_test_assert_str_eq(s_last_dialog_text, "Hold Center to unlock");
  pbl_test_assert_eq(s_last_dialog_priority, ModalPriorityAlarm);
}

PBL_TEST(button_lock, hint_stays_at_alert_below_alert_modals) {
  button_lock_engage();

  // An incoming call is below Alert, where the hint is already visible.
  s_modal_enabled = true;
  s_modal_properties = ModalProperty_Exists;
  s_modal_top_focused_priority = ModalPriorityPhone;

  pbl_test_assert(prv_press(BUTTON_ID_UP));
  pbl_test_assert(prv_release(BUTTON_ID_UP));
  pbl_test_assert_eq(s_last_dialog_priority, ModalPriorityAlert);
}

PBL_TEST(button_lock, lock_toasts_stay_at_alert) {
  s_modal_enabled = true;
  s_modal_properties = ModalProperty_Exists;
  s_modal_top_focused_priority = ModalPriorityAlarm;

  // The lock/unlock feedback must never cover an alarm.
  button_lock_engage();
  pbl_test_assert(button_lock_is_locked());
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Locked");
  pbl_test_assert_eq(s_last_dialog_priority, ModalPriorityAlert);

  prv_unlock();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Unlocked");
  pbl_test_assert_eq(s_last_dialog_priority, ModalPriorityAlert);
}

PBL_TEST(button_lock, unlock_restores_touch_pref) {
  button_lock_engage();
  pbl_test_assert(!s_touch_enabled);

  s_touch_pref_enabled = false;
  prv_unlock();
  pbl_test_assert(!button_lock_is_locked());
  // Touch comes back to the persisted pref, not blindly on.
  pbl_test_assert(!s_touch_enabled);

  button_lock_engage();
  s_touch_pref_enabled = true;
  prv_unlock();
  pbl_test_assert(s_touch_enabled);
}

PBL_TEST(button_lock, continuous_hold_toggles_once) {
  button_lock_engage();

  prv_press(BUTTON_ID_SELECT);
  prv_complete_hold();
  pbl_test_assert(!button_lock_is_locked());

  // Still holding: the timer must not be re-armed.
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));

  prv_release(BUTTON_ID_SELECT);
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, timer_fire_after_release_race) {
  button_lock_engage();
  prv_press(BUTTON_ID_SELECT);

  // Timer fires, but the gesture is released before Main runs the
  // posted callback: the toggle must not happen.
  fake_work_fire(&s_hold_timer);
  prv_release(BUTTON_ID_SELECT);
  prv_invoke_kernel_cb();

  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, unlock_while_hint_visible_pops_it) {
  button_lock_engage();

  s_num_dialogs_created = 0;
  prv_press(BUTTON_ID_UP);
  prv_release(BUTTON_ID_UP);
  pbl_test_assert_eq(s_num_dialogs_created, 1);

  s_num_dialogs_popped = 0;
  prv_unlock();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert_eq(s_num_dialogs_popped, 1);
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Unlocked");
}

PBL_TEST(button_lock, rebinding_the_last_gesture_releases_the_lock) {
  prv_bind_hold(BUTTON_ID_BACK);
  button_lock_engage();

  // Another gesture still releases the lock, so it stays.
  s_ql_hold_enabled[BUTTON_ID_SELECT] = false;
  button_lock_handle_prefs_changed();
  prv_invoke_kernel_cb();
  pbl_test_assert(button_lock_is_locked());

  s_ql_hold_app[BUTTON_ID_BACK] = APP_ID_MUSIC;
  button_lock_handle_prefs_changed();
  prv_invoke_kernel_cb();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Unlocked");
}

// Auto-lock
///////////////////////////////////////////////////////////////////////////////

PBL_TEST(button_lock, auto_lock_off_by_default) {
  prv_activity();
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, auto_lock_engages_after_idle) {
  s_pref_auto_ms = 30000;
  prv_activity();
  pbl_test_assert_eq(fake_work_timeout_ms(&s_auto_timer), 30000);

  prv_expire_auto_lock();

  pbl_test_assert(button_lock_is_locked());
  pbl_test_assert_eq(s_num_short_pulses, 1);
  pbl_test_assert(!s_touch_enabled);
  pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Locked");
}

PBL_TEST(button_lock, auto_lock_needs_an_unlock_gesture) {
  prv_unbind_all();
  s_pref_auto_ms = 30000;
  prv_activity();
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, rebinding_the_last_gesture_stops_the_countdown) {
  s_pref_auto_ms = 30000;
  prv_activity();
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));

  prv_unbind_all();
  button_lock_handle_prefs_changed();
  prv_invoke_kernel_cb();
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, auto_lock_respects_pause) {
  s_pref_auto_ms = 30000;
  s_pref_auto_paused = true;
  prv_activity();
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, auto_lock_disarmed_until_first_activity) {
  s_pref_auto_ms = 30000;
  button_lock_disarm_auto_lock_for_test();
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));

  // Nothing but real activity may arm it, so a charger change must not either.
  button_lock_handle_charger_change(false /* is_plugged */);
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));

  prv_activity();
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, auto_lock_postponed_while_charging) {
  s_pref_auto_ms = 30000;
  prv_activity();

  s_is_plugged = true;
  prv_expire_auto_lock();

  pbl_test_assert(!button_lock_is_locked());
  // Postponed, not cancelled: the cable can go away without any activity.
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));

  s_is_plugged = false;
  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, charging_does_not_release_an_engaged_lock) {
  s_pref_auto_ms = 30000;
  prv_activity();
  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());

  button_lock_handle_charger_change(true /* is_plugged */);
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, auto_lock_ignores_charger_when_pref_off) {
  s_pref_auto_ms = 30000;
  s_pref_auto_not_charging = false;
  s_is_plugged = true;
  prv_activity();

  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, auto_lock_postponed_while_modal_focused) {
  s_pref_auto_ms = 30000;
  prv_activity();

  // An alarm or an incoming call must stay dismissable.
  s_modal_enabled = true;
  s_modal_properties = ModalProperty_Exists;
  prv_expire_auto_lock();

  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, auto_lock_scope_general_use) {
  s_pref_auto_ms = 30000;
  s_pref_auto_scope = ButtonLockAutoScopeGeneralUse;
  s_workout_ongoing = true;
  prv_activity();

  prv_expire_auto_lock();
  pbl_test_assert(!button_lock_is_locked());

  s_workout_ongoing = false;
  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, auto_lock_scope_during_activity) {
  s_pref_auto_ms = 30000;
  s_pref_auto_scope = ButtonLockAutoScopeDuringActivity;
  prv_activity();

  prv_expire_auto_lock();
  pbl_test_assert(!button_lock_is_locked());

  s_workout_ongoing = true;
  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, auto_lock_idle_while_locked) {
  s_pref_auto_ms = 30000;
  prv_activity();
  button_lock_engage();
  pbl_test_assert(button_lock_is_locked());
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));

  // Buttons pressed while locked must not re-arm it either.
  prv_press(BUTTON_ID_SELECT);
  prv_release(BUTTON_ID_SELECT);
  pbl_test_assert(!fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, auto_lock_rearms_after_unlock) {
  s_pref_auto_ms = 30000;
  prv_activity();
  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());

  prv_unlock();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));
}

PBL_TEST(button_lock, touch_activity_restarts_the_countdown) {
  s_pref_auto_ms = 30000;
  prv_activity();
  pbl_delayed_work_cancel(&s_auto_timer);

  button_lock_handle_activity();
  pbl_test_assert(fake_work_is_scheduled(&s_auto_timer));
}

// Lock combo
///////////////////////////////////////////////////////////////////////////////

static const struct {
  ButtonLockCombo combo;
  ButtonId first;
  ButtonId second;
  //! A button outside the combo.
  ButtonId other;
  const char *hint;
} s_combos[] = {
  {ButtonLockComboBackDown, BUTTON_ID_BACK, BUTTON_ID_DOWN, BUTTON_ID_UP,
   "Hold Back + Down to unlock"},
  {ButtonLockComboUpSelect, BUTTON_ID_UP, BUTTON_ID_SELECT, BUTTON_ID_BACK,
   "Hold Up + Center to unlock"},
  {ButtonLockComboSelectDown, BUTTON_ID_SELECT, BUTTON_ID_DOWN, BUTTON_ID_UP,
   "Hold Center + Down to unlock"},
};

//! Hold the Back + Down combo until the lock toggles.
static void prv_toggle_with_combo(void) {
  prv_press(BUTTON_ID_BACK);
  prv_press(BUTTON_ID_DOWN);
  prv_complete_hold();
  prv_release(BUTTON_ID_BACK);
  prv_release(BUTTON_ID_DOWN);
}

PBL_TEST(button_lock, combo_off_is_inert) {
  const int num_timer_starts_before = s_fake_work_num_arm_calls;

  pbl_test_assert(!prv_press(BUTTON_ID_BACK));
  pbl_test_assert(!prv_press(BUTTON_ID_DOWN));
  pbl_test_assert_eq(s_fake_work_num_arm_calls, num_timer_starts_before);
  pbl_test_assert(!prv_release(BUTTON_ID_BACK));
  pbl_test_assert(!prv_release(BUTTON_ID_DOWN));
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, each_combo_locks_and_unlocks) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_combos); i++) {
    prv_unbind_all();
    s_pref_combo = s_combos[i].combo;
    s_num_cancel_force_quit_calls = 0;
    s_num_watchface_reset_calls = 0;

    pbl_test_assert(!prv_press(s_combos[i].first));
    pbl_test_assert(prv_press(s_combos[i].second));
    pbl_test_assert_eq(s_num_cancel_force_quit_calls, 1);
    pbl_test_assert_eq(s_num_watchface_reset_calls, 1);
    pbl_test_assert_eq(fake_work_timeout_ms(&s_hold_timer), 2000);
    prv_complete_hold();
    pbl_test_assert(button_lock_is_locked());
    pbl_test_assert_str_eq(s_last_dialog_text, "Buttons Locked");

    // The first button's DOWN was delivered, so its UP must be too.
    pbl_test_assert(!prv_release(s_combos[i].first));
    pbl_test_assert(prv_release(s_combos[i].second));

    // Pressing anything else while locked names the combo.
    s_dialog_callbacks.unload(nullptr);
    prv_press(s_combos[i].other);
    pbl_test_assert_str_eq(s_last_dialog_text, s_combos[i].hint);
    prv_release(s_combos[i].other);

    prv_press(s_combos[i].first);
    prv_press(s_combos[i].second);
    prv_complete_hold();
    pbl_test_assert(!button_lock_is_locked());
    pbl_test_assert(prv_release(s_combos[i].first));
    pbl_test_assert(prv_release(s_combos[i].second));
  }
}

PBL_TEST(button_lock, combo_unlocks_a_quick_launch_lock) {
  s_pref_combo = ButtonLockComboBackDown;
  button_lock_engage();

  // The Quick Launch gesture is named first.
  prv_press(BUTTON_ID_UP);
  prv_release(BUTTON_ID_UP);
  pbl_test_assert_str_eq(s_last_dialog_text, "Hold Center to unlock");

  prv_toggle_with_combo();
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, combo_release_before_timeout_aborts) {
  s_pref_combo = ButtonLockComboBackDown;

  prv_press(BUTTON_ID_BACK);
  prv_press(BUTTON_ID_DOWN);
  pbl_test_assert(!prv_release(BUTTON_ID_BACK));
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));
  // The second button's DOWN was swallowed, so its UP must be too.
  pbl_test_assert(prv_release(BUTTON_ID_DOWN));
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, combo_third_button_cancels_pending) {
  s_pref_combo = ButtonLockComboBackDown;

  prv_press(BUTTON_ID_BACK);
  prv_press(BUTTON_ID_DOWN);
  pbl_test_assert(!prv_press(BUTTON_ID_SELECT));
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));

  prv_release(BUTTON_ID_SELECT);
  prv_release(BUTTON_ID_BACK);
  prv_release(BUTTON_ID_DOWN);
  pbl_test_assert(!button_lock_is_locked());
}

PBL_TEST(button_lock, combo_no_watchface_reset_in_app) {
  s_pref_combo = ButtonLockComboBackDown;
  s_watchface_running = false;

  prv_press(BUTTON_ID_BACK);
  prv_press(BUTTON_ID_DOWN);
  pbl_test_assert_eq(s_num_watchface_reset_calls, 0);
  pbl_test_assert_eq(s_num_cancel_force_quit_calls, 1);
  prv_release(BUTTON_ID_BACK);
  prv_release(BUTTON_ID_DOWN);
}

PBL_TEST(button_lock, combo_continuous_hold_toggles_once) {
  s_pref_combo = ButtonLockComboBackDown;

  prv_press(BUTTON_ID_BACK);
  prv_press(BUTTON_ID_DOWN);
  prv_complete_hold();
  pbl_test_assert(button_lock_is_locked());
  pbl_test_assert(!fake_work_is_scheduled(&s_hold_timer));

  prv_release(BUTTON_ID_BACK);
  prv_release(BUTTON_ID_DOWN);
  pbl_test_assert(button_lock_is_locked());
}

PBL_TEST(button_lock, switching_off_the_only_gesture_releases_the_lock) {
  prv_unbind_all();
  s_pref_combo = ButtonLockComboBackDown;
  prv_toggle_with_combo();
  pbl_test_assert(button_lock_is_locked());

  s_pref_combo = ButtonLockComboOff;
  button_lock_handle_prefs_changed();
  prv_invoke_kernel_cb();
  pbl_test_assert(!button_lock_is_locked());
  pbl_test_assert(s_touch_enabled);
}

PBL_TEST(button_lock, auto_lock_with_only_the_combo) {
  prv_unbind_all();
  s_pref_combo = ButtonLockComboBackDown;
  s_pref_auto_ms = 30000;
  prv_activity();

  prv_expire_auto_lock();
  pbl_test_assert(button_lock_is_locked());

  prv_toggle_with_combo();
  pbl_test_assert(!button_lock_is_locked());
}
