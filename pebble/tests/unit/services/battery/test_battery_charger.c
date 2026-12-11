/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_charger.h"

#include <fake_events.h>
#include <pbl_test.h>
#include <pebble/services/battery/battery_charger.h>

PBL_TEST_SETUP(battery_charger) {
  fake_charger_reset();
  fake_event_init();
  battery_force_charge_enable(true);
  battery_charger_init();
}

PBL_TEST(battery_charger, follows_the_charger) {
  pbl_test_assert(!battery_is_usb_connected());
  pbl_test_assert(!battery_charge_controller_thinks_we_are_charging());

  s_charger.online = true;
  s_charger.charging = true;

  pbl_test_assert(battery_is_usb_connected());
  pbl_test_assert(battery_charge_controller_thinks_we_are_charging());
}

PBL_TEST(battery_charger, plugging_posts_a_connection_event) {
  fake_charger_set_online(true);

  pbl_test_assert_eq(fake_event_get_count(), 1U);
  pbl_test_assert_eq(fake_event_get_last().type, PEBBLE_BATTERY_CONNECTION_EVENT);
  pbl_test_assert(fake_event_get_last().battery_connection.is_connected);

  fake_charger_set_online(false);

  pbl_test_assert_eq(fake_event_get_count(), 2U);
  pbl_test_assert(!fake_event_get_last().battery_connection.is_connected);
}

PBL_TEST(battery_charger, forced_off_reads_as_unplugged) {
  s_charger.online = true;
  s_charger.charging = true;

  battery_force_charge_enable(false);

  pbl_test_assert(!s_charger.enabled);
  pbl_test_assert(!battery_is_usb_connected());
  pbl_test_assert(!battery_charge_controller_thinks_we_are_charging());

  // Plugging while forced off reads as unplugged too
  fake_charger_set_online(true);
  pbl_test_assert(!fake_event_get_last().battery_connection.is_connected);

  battery_force_charge_enable(true);

  pbl_test_assert(s_charger.enabled);
  pbl_test_assert(battery_is_usb_connected());
  pbl_test_assert(battery_charge_controller_thinks_we_are_charging());
}
