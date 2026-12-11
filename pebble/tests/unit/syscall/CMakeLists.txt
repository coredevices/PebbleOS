# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_syscalls
  SOURCES
    pebble/src/syscall/syscall.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_app_worker_syscalls
  SOURCES
    pebble/src/syscall/app_worker_syscalls.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_app_pp_syscalls
  SOURCES
    pebble/src/syscall/app_pp_syscalls.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_speaker_syscalls
  SOURCES
    pebble/src/syscall/syscall_speaker.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)
