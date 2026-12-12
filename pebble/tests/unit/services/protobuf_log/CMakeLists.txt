# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_protobuf_log
  MODULES time
  SOURCES
    pebble/src/services/protobuf_log/protobuf_log.c
    pebble/src/services/protobuf_log/protobuf_log_hr.c
    pebble/src/services/protobuf_log/protobuf_log_activity_sessions.c
    pebble/src/services/protobuf_log/protobuf_log_test.c
    pebble/src/services/protobuf_log/protobuf_log_util.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/services/protobuf_log/protobuf_log_test_helpers.c
  LIBS nanopb protobuf_log_schemas
)
