# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_flash_partition
  SOURCES
    tests/unit/support/fakes/fake_spi_flash.c
    tests/unit/boards/flash_partitions_single_slot.c
)
