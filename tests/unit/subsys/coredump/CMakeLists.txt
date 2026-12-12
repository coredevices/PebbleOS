# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_coredump
  SOURCES
    subsys/coredump/coredump.c
    subsys/coredump/backends/flash.c
    tests/unit/support/fakes/fake_spi_flash.c
  DEFINES CONFIG_COREDUMP_BACKEND_FLASH_IMAGES=2
)
