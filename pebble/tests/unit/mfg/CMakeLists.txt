# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_mfg_serials
  SOURCES
    pebble/src/mfg/mfg_serials.c
  DEFINES CONFIG_FLASH_OTP=1
  PLATFORMS emery
)
