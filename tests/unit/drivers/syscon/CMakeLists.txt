# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_syscon
  SOURCES
    drivers/base/device.c
    drivers/syscon/syscon.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
)
