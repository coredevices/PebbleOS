# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_battery_charger
  SOURCES
    pebble/src/services/battery/battery_charger.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_unit_test(test_battery_state_fuel_gauge
  SOURCES
    pebble/src/services/battery/fuel_gauge/battery_state.c
    lib/fuel_gauge/fuel_gauge.c
    lib/fuel_gauge/thevenin.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_FUEL_GAUGE_THEVENIN
    CONFIG_FUEL_GAUGE_THEVENIN_RC_MILLIOHM=0
    CONFIG_FUEL_GAUGE_THEVENIN_RC_TAU_MS=0
    CONFIG_FUEL_GAUGE_THEVENIN_R_TEMP_COEFF_PPM=30000
    CONFIG_FUEL_GAUGE_THEVENIN_VOLTAGE_NOISE_UV=15000
    CONFIG_FUEL_GAUGE_THEVENIN_CURRENT_NOISE_UA=5000
    CONFIG_SERVICE_BATTERY_STATE_STORE
    CONFIG_SERVICE_BATTERY_LOG_LEVEL=0
)

# The library is not free software: the test fakes it, with a header of the interface the service
# uses.
pebble_unit_test(test_battery_state_nrf_fuel_gauge
  SOURCES
    pebble/src/services/battery/fuel_gauge/battery_state.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
  INCLUDES
    pebble/tests/unit/services/battery/nrf_fuel_gauge
  DEFINES
    CONFIG_BATTERY_SOC_NRF_FUEL_GAUGE
    CONFIG_BOARD_OBELIX
    CONFIG_SERVICE_BATTERY_IDLE_CURRENT_UA=1500
    CONFIG_SERVICE_BATTERY_STATE_STORE
    CONFIG_SERVICE_BATTERY_LOG_LEVEL=0
)
