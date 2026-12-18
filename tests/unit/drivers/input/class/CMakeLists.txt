# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_input_class
  SOURCES
    drivers/base/device.c
    drivers/input/input.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
)
