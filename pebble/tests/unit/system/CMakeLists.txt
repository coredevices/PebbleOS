# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_factory_reset
  SOURCES
    pebble/src/system/factory_reset.c
  DEFINES CONFIG_SERVICE_BLOB_DB
)

pebble_unit_test(test_fw_reset
  SOURCES
    pebble/src/system/fw_reset.c
)
