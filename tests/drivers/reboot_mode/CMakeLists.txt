# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_reboot_mode
  SOURCES
    drivers/base/device.c
    drivers/nvmem/nvmem.c
    drivers/reboot_mode/reboot_mode.c
    drivers/reboot_mode/nvmem.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
)
