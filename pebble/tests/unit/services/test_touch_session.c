/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>

#include <fake_rtc.h>
#include <pbl_test.h>
#include <pebble/services/touch/touch_session.h>
#include <pebble/ui/modals/modal_manager.h>

// Stubs

// The session's environmental overrides; each test drives them directly.
static bool s_watchface_running;
bool app_manager_is_watchface_running(void) {
  return s_watchface_running;
}

static bool s_modal_enabled;
static ModalProperty s_modal_properties;
bool modal_manager_get_enabled(void) {
  return s_modal_enabled;
}
ModalProperty modal_manager_get_properties(void) {
  return s_modal_properties;
}

static bool s_light_on;
bool light_is_on(void) {
  return s_light_on;
}

static bool s_light_lit_by_touch;
bool light_is_lit_by_touch(void) {
  return s_light_on && s_light_lit_by_touch;
}

// The session deadline follows the backlight timeout pref, sampled per arm.
static uint32_t s_backlight_timeout_ms;
uint32_t backlight_get_timeout_ms(void) {
  return s_backlight_timeout_ms;
}

#define MS_TO_TICKS(ms) (((ms) * (uint64_t)PBL_TICK_HZ) / 1000)
#define TIMEOUT_TICKS   MS_TO_TICKS(s_backlight_timeout_ms)

// setup and teardown
PBL_TEST_SETUP(touch_session) {
  fake_rtc_init(1000 /* initial_ticks */, 0 /* initial_time */);
  // Guarded posture: idle watchface, no modal, backlight off.
  s_watchface_running = true;
  s_modal_enabled = false;
  s_modal_properties = ModalPropertyDefault;
  s_light_on = false;
  s_light_lit_by_touch = false;
  s_backlight_timeout_ms = 3000;
  touch_session_reset();
}

PBL_TEST_TEARDOWN(touch_session) {
}

// tests
PBL_TEST(touch_session, inactive_by_default) {
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, arm_activates_until_deadline) {
  touch_session_arm(TouchSessionArmSource_WakeGesture);
  pbl_test_assert(touch_session_is_active());

  fake_rtc_increment_ticks(TIMEOUT_TICKS - 1);
  pbl_test_assert(touch_session_is_active());

  fake_rtc_increment_ticks(1);
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, extend_pushes_deadline) {
  touch_session_arm(TouchSessionArmSource_Button);

  fake_rtc_increment_ticks(TIMEOUT_TICKS - 1);
  touch_session_extend();

  // Past the original deadline, still inside the extended one.
  fake_rtc_increment_ticks(TIMEOUT_TICKS - 1);
  pbl_test_assert(touch_session_is_active());

  fake_rtc_increment_ticks(1);
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, extend_while_inactive_is_a_noop) {
  // Gated contact must not keep the session alive, let alone open it.
  touch_session_extend();
  pbl_test_assert(!touch_session_is_active());

  // Same after an armed session has expired.
  touch_session_arm(TouchSessionArmSource_WakeGesture);
  fake_rtc_increment_ticks(TIMEOUT_TICKS);
  touch_session_extend();
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, non_watchface_is_active) {
  s_watchface_running = false;
  pbl_test_assert(touch_session_is_active());
}

PBL_TEST(touch_session, focused_modal_is_active) {
  s_modal_enabled = true;
  s_modal_properties = 0; // focused
  pbl_test_assert(touch_session_is_active());
}

PBL_TEST(touch_session, unfocused_modal_stays_guarded) {
  s_modal_enabled = true;
  s_modal_properties = ModalProperty_Unfocused;
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, disabled_modal_stays_guarded) {
  // Properties say focused, but the modal stack is disabled.
  s_modal_enabled = false;
  s_modal_properties = 0;
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, lit_backlight_is_active) {
  s_light_on = true;
  pbl_test_assert(touch_session_is_active());
}

PBL_TEST(touch_session, touch_lit_backlight_stays_guarded) {
  // A backlight kept on by touch alone must not keep the session open.
  s_light_on = true;
  s_light_lit_by_touch = true;
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, extend_in_menu_arms_deadline) {
  // Touching inside a menu (non-watchface => active) arms the deadline, so
  // touch stays live briefly after backing out to the watchface.
  s_watchface_running = false;
  touch_session_extend();

  s_watchface_running = true;
  pbl_test_assert(touch_session_is_active());

  fake_rtc_increment_ticks(TIMEOUT_TICKS);
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, reset_closes_deadline) {
  touch_session_arm(TouchSessionArmSource_WakeGesture);
  pbl_test_assert(touch_session_is_active());

  touch_session_reset();
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, deadline_follows_backlight_timeout_pref) {
  // The pref is sampled when the session is armed, not cached at init.
  s_backlight_timeout_ms = 10000;
  touch_session_arm(TouchSessionArmSource_WakeGesture);

  fake_rtc_increment_ticks(MS_TO_TICKS(10000) - 1);
  pbl_test_assert(touch_session_is_active());
  fake_rtc_increment_ticks(1);
  pbl_test_assert(!touch_session_is_active());

  // A shortened pref applies from the next arm.
  s_backlight_timeout_ms = 1000;
  touch_session_arm(TouchSessionArmSource_Button);
  fake_rtc_increment_ticks(MS_TO_TICKS(1000));
  pbl_test_assert(!touch_session_is_active());
}

PBL_TEST(touch_session, reset_leaves_overrides) {
  touch_session_arm(TouchSessionArmSource_Button);
  touch_session_reset();

  // Environmental overrides are not the deadline's business.
  s_watchface_running = false;
  pbl_test_assert(touch_session_is_active());
}
