# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_hwspinlock
  SOURCES
    drivers/base/device.c
    drivers/hwspinlock/hwspinlock.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_HWSPINLOCK_TIMEOUT_US=10
)
