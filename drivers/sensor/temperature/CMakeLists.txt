# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources_ifdef(CONFIG_SENSOR_TEMP_NRF5 nrf5.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_TEMP_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_TEMP_SIM sim.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_TEMP_STM32F4_ADC stm32f4_adc.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_TEMP_STM32H7_ADC stm32h7_adc.c)
