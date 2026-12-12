/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <fake_pbl_malloc.h>
#include <fake_rtc.h>
#include <fake_session.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/services/debounced_connection_service.h>
#include <pebble/syscall/syscall.h>

#define DISCONNECT_HIDE_DURATION_SECS 25

// Fakes
///////////////////////////////////////////////////////////

static bool s_default_connection_state;
static unsigned int s_event_count = 0;
static PebbleEvent s_cached_event;

static struct fake_transport *s_transport;
static struct pbl_pp_session *s_session;

bool remote_is_connected(void) {
  return s_default_connection_state;
}

void event_put(PebbleEvent *event) {
  s_event_count++;

  s_cached_event = (PebbleEvent){
    .type = event->type,
    .bluetooth.comm_session_event = event->bluetooth.comm_session_event
  };
}

// Helper functions
///////////////////////////////////////////////////////////
static void init(bool connected) {
  if (connected) {
    s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
    s_session = fake_transport_set_connected(s_transport, true);
  }

  s_default_connection_state = connected;

  debounced_connection_service_init();
}

static void check_connected(void) {
  // Connected = true
  pbl_test_assert(sys_mobile_app_is_connected_debounced());
}

static void check_waiting_to_send_disconnect(void) {
  // Connected = true
  pbl_test_assert(sys_mobile_app_is_connected_debounced());
}

static void check_waiting_to_send_second_disconnect(void) {
  // Connected = false
  pbl_test_assert(!sys_mobile_app_is_connected_debounced());
}

static void check_disconnected(void) {
  // Connected = false
  pbl_test_assert(!sys_mobile_app_is_connected_debounced());
}

static void prv_send_connection_event(bool is_connected) {
  //! Get connected event
  PebbleCommSessionEvent event = {
    .is_open = is_connected,
    .is_system = true,
  };
  debounced_connection_service_handle_event(&event);
}

static void prv_assert_event_received(bool is_connected) {
  pbl_test_assert_eq(s_event_count, 1);
  pbl_test_assert_eq((bool)(s_cached_event.bluetooth.comm_session_event.is_open),
                     (bool)(is_connected));
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_TEARDOWN(debounced_connection_service) {
  s_event_count = 0;
  fake_wallclock_work_cleanup();
  fake_comm_session_cleanup();
}

PBL_TEST(debounced_connection_service, connected_to_disconnected) {
  init(true /* connected */);

  check_connected();

  //! Get disconnected event
  prv_send_connection_event(false);

  check_waiting_to_send_disconnect();

  // No event put, not even just before the timer fires
  fake_wallclock_work_advance(1, DISCONNECT_HIDE_DURATION_SECS - 1);
  pbl_test_assert_eq(s_event_count, 0);

  //! Timer fires
  fake_wallclock_work_advance(1, 1);

  // Event put
  prv_assert_event_received(false);

  check_disconnected();
}

PBL_TEST(debounced_connection_service, disconnected_to_connected) {
  init(false /* disconnected */);

  check_disconnected();

  //! Get connected event
  prv_send_connection_event(true);

  // Event put
  prv_assert_event_received(true);

  check_connected();
}

PBL_TEST(debounced_connection_service, connected_to_connected) {
  init(true /* connected */);

  check_connected();

  //! Get connected event
  prv_send_connection_event(true);

  check_connected();

  // Event put
  prv_assert_event_received(true);
}

PBL_TEST(debounced_connection_service, disconnected_to_disconnected) {
  //! Currently disconnected
  init(false /* disconnected */);

  check_disconnected();

  //! Get disconnected event
  prv_send_connection_event(false);

  check_waiting_to_send_second_disconnect();

  // No event put
  pbl_test_assert_eq(s_event_count, 0);
}

PBL_TEST(debounced_connection_service, disconnected_wait_disconnected) {
  //! Currently disconnected
  init(false /* disconnected */);

  check_disconnected();

  //! Get disconnected event
  prv_send_connection_event(false);

  check_waiting_to_send_second_disconnect();

  //! Timer fires
  fake_wallclock_work_advance(1, DISCONNECT_HIDE_DURATION_SECS);

  check_disconnected();

  // Event put
  prv_assert_event_received(false);
}

PBL_TEST(debounced_connection_service, reconnected_quickly) {
  //! Currently connected
  init(true /* connected */);

  check_connected();

  //! Get disconnected event
  prv_send_connection_event(false);
  check_waiting_to_send_disconnect();

  // No event put
  pbl_test_assert_eq(s_event_count, 0);

  //! Get connected event before timer fires
  prv_send_connection_event(true);

  check_connected();

  // No event put
  pbl_test_assert_eq(s_event_count, 0);
}
