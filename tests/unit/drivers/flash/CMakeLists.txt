# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_flash_api
  SOURCES
    drivers/base/device.c
    drivers/flash/flash.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_FLASH_LOG_LEVEL=0
)

pbl_unit_test(test_spi_nor
  SOURCES
    drivers/base/device.c
    drivers/flash/flash.c
    drivers/flash/at25xe021a.c
    drivers/flash/gd25lq255e.c
    drivers/flash/gd25q256e.c
    drivers/flash/py25q128ha.c
    drivers/flash/otp.c
    drivers/flash/spi_nor.c
    drivers/regulator/regulator.c
    drivers/spi/mem/spi_mem.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_FLASH_LOG_LEVEL=0
    CONFIG_DRIVER_SPI_MEM_LOG_LEVEL=0
)
