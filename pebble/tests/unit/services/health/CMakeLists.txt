# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_health
  MODULES time
  SOURCES
    pebble/apps/common/applib/health_service.c
    pebble/apps/common/process_management/pebble_process_info.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CAPABILITY_HAS_HEALTH_TRACKING=1 CONFIG_SERVICE_ACTIVITY
)
