# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_kernel_applib_state
  SOURCES
    pebble/kernel/kernel_applib_state.c
)

pebble_unit_test(test_remote_input
  SOURCES
    pebble/kernel/remote_input.c
    pebble/kernel/input_buttons.c
    subsys/input/input.c
  DEFINES
    CONFIG_SERVICE_TOUCH
)

pebble_unit_test(test_pp
  SOURCES
    pebble/kernel/pp.c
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
    pebble/kernel/events.c
  DEFINES CONFIG_ARCH_POSIX
)
