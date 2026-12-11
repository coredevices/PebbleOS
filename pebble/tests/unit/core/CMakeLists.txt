# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_system_applib_state
  SOURCES
    pebble/src/core/system_applib_state.c
)

pebble_unit_test(test_pp
  SOURCES
    pebble/src/core/pp.c
    subsys/pp/session.c
    subsys/pp/send_queue.c
  INCLUDES subsys/pp
  DEFINES
    CONFIG_PP_LOG_LEVEL=0
)

pebble_unit_test(test_rand
  MODULES rand
)

pebble_unit_test(test_events
  SOURCES
    pebble/src/core/events.c
  DEFINES CONFIG_ARCH_POSIX
)
