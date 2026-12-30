# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_mbox
  SOURCES
    drivers/base/device.c
    drivers/mbox/mbox.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
)
