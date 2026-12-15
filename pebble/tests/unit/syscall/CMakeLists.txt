# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_syscalls
  SOURCES
    pebble/src/applib/logging_syscalls.c
    pebble/src/core/thread_syscalls.c
    pebble/src/syscall/syscall.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)
