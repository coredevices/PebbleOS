# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_settings
  MODULES settings
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    subsys/logging/hexdump.c
)
