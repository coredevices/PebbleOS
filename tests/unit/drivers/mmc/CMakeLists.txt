# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_mmc
  SOURCES
    drivers/base/device.c
    drivers/disk/disk.c
    drivers/disk/mmc.c
    drivers/mmc/mmc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DISK_MMC_BOUNCE_SECTORS=4
    CONFIG_DRIVER_DISK_LOG_LEVEL=0
    CONFIG_DRIVER_MMC_LOG_LEVEL=0
)

pbl_unit_test(test_sdio
  SOURCES
    drivers/base/device.c
    drivers/mmc/mmc.c
    drivers/mmc/sdio.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_MMC_LOG_LEVEL=0
)
