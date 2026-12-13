/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/dark_mode_service.h>
#include <pebble/applib/dark_mode_service_private.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>

// Fake event service
//////////////////////////////////////////
static int s_subscribe_count;
static int s_unsubscribe_count;
static EventServiceInfo *s_subscribed_info;

void event_service_client_subscribe(EventServiceInfo *info) {
  s_subscribe_count++;
  s_subscribed_info = info;
}

void event_service_client_unsubscribe(EventServiceInfo *info) {
  s_unsubscribe_count++;
  pbl_test_assert_ptr_eq(info, s_subscribed_info);
  s_subscribed_info = nullptr;
}

// State and syscall
//////////////////////////////////////////
static DarkModeServiceState s_state;
static bool s_is_dark;

DarkModeServiceState *app_state_get_dark_mode_service_state(void) {
  return &s_state;
}

bool sys_dark_mode_is_active(void) {
  return s_is_dark;
}

// Handler bookkeeping
//////////////////////////////////////////
static int s_calls;
static bool s_last_is_dark;

static void prv_handler(bool is_dark) {
  s_calls++;
  s_last_is_dark = is_dark;
}

static void prv_put_event(void) {
  pbl_test_assert(s_subscribed_info);
  PebbleEvent event = {.type = PEBBLE_DARK_MODE_CHANGE_EVENT};
  s_subscribed_info->handler(&event, s_subscribed_info->context);
}

PBL_TEST_SETUP(dark_mode_service) {
  s_subscribe_count = 0;
  s_unsubscribe_count = 0;
  s_subscribed_info = nullptr;
  s_is_dark = false;
  s_calls = 0;
  s_last_is_dark = false;
  dark_mode_service_state_init(&s_state);
}

PBL_TEST(dark_mode_service, peek) {
  pbl_test_assert(!dark_mode_service_peek());
  s_is_dark = true;
  pbl_test_assert(dark_mode_service_peek());
}

PBL_TEST(dark_mode_service, subscribe_calls_handler_with_the_new_state) {
  dark_mode_service_subscribe(prv_handler);
  pbl_test_assert_eq(s_subscribe_count, 1);
  pbl_test_assert_eq(s_subscribed_info->type, PEBBLE_DARK_MODE_CHANGE_EVENT);

  s_is_dark = true;
  prv_put_event();
  pbl_test_assert_eq(s_calls, 1);
  pbl_test_assert(s_last_is_dark);

  s_is_dark = false;
  prv_put_event();
  pbl_test_assert_eq(s_calls, 2);
  pbl_test_assert(!s_last_is_dark);
}

PBL_TEST(dark_mode_service, unsubscribe) {
  dark_mode_service_subscribe(prv_handler);
  dark_mode_service_unsubscribe();
  pbl_test_assert_eq(s_unsubscribe_count, 1);
  pbl_test_assert_ptr_eq(s_subscribed_info, nullptr);
  pbl_test_assert_ptr_eq(s_state.handler, nullptr);

  // Unsubscribing again does nothing
  dark_mode_service_unsubscribe();
  pbl_test_assert_eq(s_unsubscribe_count, 1);
}

PBL_TEST(dark_mode_service, subscribe_twice_replaces_the_handler) {
  dark_mode_service_subscribe(prv_handler);
  dark_mode_service_subscribe(prv_handler);
  pbl_test_assert_eq(s_subscribe_count, 2);
  pbl_test_assert_eq(s_unsubscribe_count, 1);

  s_is_dark = true;
  prv_put_event();
  pbl_test_assert_eq(s_calls, 1);
}

PBL_TEST(dark_mode_service, subscribe_null_unsubscribes) {
  dark_mode_service_subscribe(prv_handler);
  dark_mode_service_subscribe(nullptr);
  pbl_test_assert_eq(s_unsubscribe_count, 1);
  pbl_test_assert_ptr_eq(s_subscribed_info, nullptr);
}
