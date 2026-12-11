# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_battery_charger
  SOURCES
    pebble/src/services/battery/battery_charger.c
    pebble/tests/unit/support/fakes/fake_events.c
)
