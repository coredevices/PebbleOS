# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_adc
  SOURCES
    drivers/base/device.c
    drivers/adc/adc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_ADC_LOG_LEVEL=0
)
