# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_regulator
  SOURCES
    drivers/base/device.c
    drivers/regulator/regulator.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_REGULATOR_LOG_LEVEL=0
)
