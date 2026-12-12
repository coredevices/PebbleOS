# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_normal_system_app_state_machine
  SOURCES
    pebble/src/shell/normal/system_app_state_machine.c
)

pebble_unit_test(test_app_idle_timeout
  SOURCES
    pebble/src/shell/normal/app_idle_timeout.c
)

pebble_unit_test(test_battery_ui_fsm
  SOURCES
    pebble/src/shell/normal/battery_ui_fsm.c
    pebble/src/services/battery/voltage/battery_curve.c
  PLATFORMS emery
  DEFINES
    CONFIG_BATTERY_WARNING_FIRST_PERCENT=0
    CONFIG_BATTERY_WARNING_SECOND_PERCENT=0
    CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT=5
    CONFIG_SERVICE_BATTERY_CAPACITY_HOURS=144
)

pebble_unit_test(test_battery_ui_fsm_percent
  SOURCE test_battery_ui_fsm.c
  SOURCES
    pebble/src/shell/normal/battery_ui_fsm.c
    pebble/src/services/battery/voltage/battery_curve.c
  PLATFORMS emery
  DEFINES
    CONFIG_BATTERY_WARNING_FIRST_PERCENT=12
    CONFIG_BATTERY_WARNING_SECOND_PERCENT=8
    CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT=5
    CONFIG_SERVICE_BATTERY_CAPACITY_HOURS=144
)

pebble_unit_test(test_button_lock
  SOURCES
    pebble/src/shell/normal/button_lock.c
  DEFINES CONFIG_TOUCH CONFIG_SERVICE_ACTIVITY
)

pebble_unit_test(test_dark_mode_updater
  SOURCES
    pebble/src/shell/normal/dark_mode_updater.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)
