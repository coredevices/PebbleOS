/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>

#include <pbl_test.h>
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/notifications/alerts_preferences.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/notifications/alerts_private.h>

// Stubs
/////////////////////////////////
#include <fake_rtc.h>

// Overrides
/////////////////////////////////
void do_not_disturb_init(void) {
  return;
}

void do_not_disturb_handle_pref_synced(void) {
  return;
}

void vibe_intensity_init(void) {
  return;
}

static bool s_low_power_active = false;

bool low_power_is_active(void) {
  return s_low_power_active;
}

static bool s_dnd_active = false;

bool do_not_disturb_is_active(void) {
  return s_dnd_active;
}

#define NOTIFICATION_VIBE_HOLDOFF_TICKS 3073024 // Just above 3 seconds
// Setup
/////////////////////////////////

PBL_TEST_SETUP(alerts) {
  s_dnd_active = false;
  s_low_power_active = false;
  alerts_set_mask(AlertMaskAllOn);
}

PBL_TEST_TEARDOWN(alerts) {
}

// Tests
/////////////////////////////////

PBL_TEST(alerts, enabled) {
  alerts_set_mask(AlertMaskAllOn);
  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);

  // Should allow all notifications to go through
  pbl_test_assert(alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));

  // Should not allow invalid Notifications though
  pbl_test_assert(!alerts_should_notify_for_type(AlertInvalid));
}

PBL_TEST(alerts, disabled) {
  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);

  // Should not allow any notifications through
  alerts_set_mask(AlertMaskAllOff);

  pbl_test_assert(!alerts_should_notify_for_type(AlertInvalid));
  pbl_test_assert(!alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_notify_for_type(AlertPhoneCall));
}

PBL_TEST(alerts, do_not_disturb) {
  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);

  // We now allow notifications to come through in DND mode
  s_dnd_active = true;

  pbl_test_assert(alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));

  // Should not allow invalid Notifications though
  pbl_test_assert(!alerts_should_notify_for_type(AlertInvalid));
}

PBL_TEST(alerts, low_power) {
  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);

  // Should not allow any notifications through while in low power
  s_low_power_active = true;

  pbl_test_assert(!alerts_should_notify_for_type(AlertInvalid));
  pbl_test_assert(!alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_notify_for_type(AlertPhoneCall));
}

PBL_TEST(alerts, phone_calls_only) {
  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);

  alerts_set_mask(AlertMaskPhoneCalls);

  // Should allow a phone call notification
  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));

  // Should not allow any other notifications through
  pbl_test_assert(!alerts_should_notify_for_type(AlertInvalid));
  pbl_test_assert(!alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_notify_for_type(AlertReminder));
}

PBL_TEST(alerts, migration) {
  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);

  alerts_set_mask(AlertMaskAllOnLegacy);

  pbl_test_assert(alerts_get_mask() == AlertMaskAllOn);
}

PBL_TEST(alerts, call_backlight) {
  alerts_preferences_set_notification_backlight(false);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertOther));

  alerts_set_mask(AlertMaskAllOff);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));
  alerts_set_mask(AlertMaskAllOn);
  s_dnd_active = true;
  alerts_set_dnd_mask(AlertMaskAllOff);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));
  alerts_set_dnd_mask(AlertMaskPhoneCalls);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));
  alerts_preferences_dnd_set_notification_backlight(false);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));
  alerts_preferences_dnd_set_notification_backlight(true);
  alerts_set_dnd_mask(AlertMaskAllOff);
  s_dnd_active = false;

  alerts_preferences_set_notification_backlight(true);
  alerts_preferences_set_call_backlight(false);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertMobile));
  alerts_preferences_set_call_backlight(true);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));
}

PBL_TEST(alerts, call_backlight_without_call_vibration) {
  const VibeScoreId previous = alerts_preferences_get_vibe_score_for_client(VibeClient_PhoneCalls);
  alerts_preferences_set_vibe_score_for_client(VibeClient_PhoneCalls, VibeScoreId_Disabled);
  alerts_preferences_set_call_backlight(true);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));
  alerts_preferences_set_vibe_score_for_client(VibeClient_PhoneCalls, previous);
}

PBL_TEST(alerts, dnd_notification_backlight) {
  s_dnd_active = true;
  alerts_set_mask(AlertMaskAllOn);
  alerts_set_dnd_mask(AlertMaskPhoneCalls);

  // Default: whitelisted alerts still light the screen during DND
  pbl_test_assert(alerts_preferences_dnd_get_notification_backlight());
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));

  // Off: no backlight for any alert during DND, vibe decision untouched
  alerts_preferences_dnd_set_notification_backlight(false);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_vibrate_for_type(AlertPhoneCall));

  // Outside DND the toggle has no effect
  s_dnd_active = false;
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertMobile));

  alerts_preferences_dnd_set_notification_backlight(true);
}

PBL_TEST(alerts, dnd_interruptions) {
  s_dnd_active = true;
  alerts_set_dnd_mask(AlertMaskAllOff);
  alerts_set_mask(AlertMaskAllOn);

  pbl_test_assert(alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertMobile));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));

  pbl_test_assert(alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertReminder));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertReminder));

  pbl_test_assert(alerts_should_notify_for_type(AlertOther));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertOther));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertOther));

  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertPhoneCall));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));

  s_dnd_active = true;
  alerts_set_dnd_mask(AlertMaskPhoneCalls);
  alerts_set_mask(AlertMaskAllOn);

  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));
  pbl_test_assert(alerts_should_vibrate_for_type(AlertPhoneCall));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));

  pbl_test_assert(alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertMobile));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));

  pbl_test_assert(alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertReminder));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertReminder));

  pbl_test_assert(alerts_should_notify_for_type(AlertOther));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertOther));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertOther));

  s_dnd_active = true;
  alerts_set_dnd_mask(AlertMaskAllOff);
  alerts_set_mask(AlertMaskAllOff);

  pbl_test_assert(!alerts_should_notify_for_type(AlertPhoneCall));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertPhoneCall));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertPhoneCall));

  pbl_test_assert(!alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertMobile));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));

  pbl_test_assert(!alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertReminder));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertReminder));

  pbl_test_assert(!alerts_should_notify_for_type(AlertOther));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertOther));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertOther));

  s_dnd_active = false;
  alerts_set_dnd_mask(AlertMaskAllOff);
  alerts_set_mask(AlertMaskPhoneCalls);

  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));
  pbl_test_assert(alerts_should_vibrate_for_type(AlertPhoneCall));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));

  pbl_test_assert(!alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertMobile));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertMobile));

  pbl_test_assert(!alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertReminder));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertReminder));

  pbl_test_assert(!alerts_should_notify_for_type(AlertOther));
  pbl_test_assert(!alerts_should_vibrate_for_type(AlertOther));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(!alerts_should_enable_backlight_for_type(AlertOther));

  s_dnd_active = false;
  alerts_set_mask(AlertMaskAllOn);
  alerts_set_dnd_mask(AlertMaskAllOff);

  pbl_test_assert(alerts_should_notify_for_type(AlertPhoneCall));
  pbl_test_assert(alerts_should_vibrate_for_type(AlertPhoneCall));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertPhoneCall));

  pbl_test_assert(alerts_should_notify_for_type(AlertMobile));
  pbl_test_assert(alerts_should_vibrate_for_type(AlertMobile));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertMobile));

  pbl_test_assert(alerts_should_notify_for_type(AlertReminder));
  pbl_test_assert(alerts_should_vibrate_for_type(AlertReminder));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertReminder));

  pbl_test_assert(alerts_should_notify_for_type(AlertOther));
  pbl_test_assert(alerts_should_vibrate_for_type(AlertOther));
  alerts_set_notification_vibe_timestamp();
  fake_rtc_set_ticks(pbl_uptime_ticks() + NOTIFICATION_VIBE_HOLDOFF_TICKS);
  pbl_test_assert(alerts_should_enable_backlight_for_type(AlertOther));
}
