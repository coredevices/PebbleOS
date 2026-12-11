# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_profiler
  SOURCES
    subsys/profiler/profiler.c
  DEFINES
    CONFIG_PROFILER=1
    CONFIG_PROFILER_LOG_LEVEL=LOG_LEVEL_INFO
    UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)
