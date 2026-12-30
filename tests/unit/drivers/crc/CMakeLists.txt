# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_crc_class
  SOURCES
    drivers/base/device.c
    drivers/crc/crc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_CRC_LOG_LEVEL=0
)
