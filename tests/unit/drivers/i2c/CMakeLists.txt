# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_i2c
  SOURCES
    drivers/base/device.c
    drivers/base/pm_runtime.c
    drivers/i2c/i2c.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_PM=1
    CONFIG_PM_LOG_LEVEL=0
    CONFIG_DRIVER_I2C_LOG_LEVEL=0
)
