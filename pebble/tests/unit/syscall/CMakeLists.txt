# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_syscalls
  SOURCES
    pebble/apps/common/applib/logging_syscalls.c
    pebble/apps/common/core/thread_syscalls.c
    pebble/apps/common/services/clock/time_syscalls.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
  FUZZ
)
