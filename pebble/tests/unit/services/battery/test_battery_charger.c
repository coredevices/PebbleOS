/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_charger.h"

#include <pbl_test.h>
#include <pebble/services/battery/battery_charger.h>

// Connection changes published, with the connection state read then
static unsigned int s_num_connection_changes;
static bool s_last_connected;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  if (chan == &battery_connection_chan) {
    s_num_connection_changes++;
    s_last_connected = battery_is_usb_connected();
  }
}

PBL_TEST_SETUP(battery_charger) {
  fake_charger_reset();
  s_num_connection_changes = 0U;
  s_last_connected = false;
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

PBL_TEST(battery_charger, plugging_publishes_a_connection_change) {
  fake_charger_set_online(true);

  pbl_test_assert_eq(s_num_connection_changes, 1U);
  pbl_test_assert(s_last_connected);

  fake_charger_set_online(false);

  pbl_test_assert_eq(s_num_connection_changes, 2U);
  pbl_test_assert(!s_last_connected);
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
  pbl_test_assert_eq(s_num_connection_changes, 1U);
  pbl_test_assert(!s_last_connected);

  battery_force_charge_enable(true);

  pbl_test_assert(s_charger.enabled);
  pbl_test_assert(battery_is_usb_connected());
  pbl_test_assert(battery_charge_controller_thinks_we_are_charging());
}
