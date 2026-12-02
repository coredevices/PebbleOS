# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_mfg_serials
  SOURCES
    pebble/mfg/mfg_serials.c
  DEFINES CONFIG_FLASH_OTP=1
  PLATFORMS emery
  OVERRIDES dummy_board
)
