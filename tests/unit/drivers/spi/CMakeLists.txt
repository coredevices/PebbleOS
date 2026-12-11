# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_spi
  SOURCES
    drivers/base/device.c
    drivers/spi/spi.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SPI_LOG_LEVEL=0
)
