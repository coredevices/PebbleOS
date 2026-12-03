# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sources battery_charger.c battery_monitor.c)
if((CONFIG_BATTERY_SOC_NRF_FUEL_GAUGE OR CONFIG_BATTERY_SOC_FUEL_GAUGE) AND
   (NOT CONFIG_RECOVERY_FW OR CONFIG_MFG))
  list(APPEND sources battery_state_store.c)
endif()
if(CONFIG_BATTERY_SOC_NRF_FUEL_GAUGE)
  list(APPEND sources
    nrf_fuel_gauge/battery_curve.c
    nrf_fuel_gauge/battery_state.c
  )
elseif(CONFIG_BATTERY_SOC_FUEL_GAUGE)
  list(APPEND sources
    fuel_gauge/battery_curve.c
    fuel_gauge/battery_state.c
  )
else()
  list(APPEND sources
    voltage/battery_curve.c
    voltage/battery_state.c
  )
endif()
pbl_library()
pbl_library_sources(${sources})
