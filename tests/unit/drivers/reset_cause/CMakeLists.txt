# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_reset_cause
  SOURCES
    drivers/base/device.c
    drivers/reset_cause/reset_cause.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
)
