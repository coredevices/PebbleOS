# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_touch_class
  SOURCES
    drivers/base/device.c
    drivers/input/touch/touch.c
    subsys/input/input.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
)
