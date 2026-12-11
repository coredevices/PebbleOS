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

pebble_unit_test(test_event_loop
  SOURCES
    pebble/src/core/event_loop.c
  DEFINES
    CONFIG_APP_SCALING
    CONFIG_BACKLIGHT_HAS_COLOR
    CONFIG_SENSOR_MAG
    CONFIG_SERVICE_APP_FETCH_ENDPOINT
    CONFIG_SERVICE_MUSIC
    CONFIG_SERVICE_SERVICES_NORMAL
    CONFIG_SERVICE_STATIONARY_MODE
    CONFIG_TOUCH
)

pebble_unit_test(test_pebble_tasks
  SOURCES
    pebble/src/core/pebble_tasks.c
  DEFINES CONFIG_KERNEL_MAX_THREADS=12
)

pebble_unit_test(test_low_power
  SOURCES
    pebble/src/core/low_power.c
)

pebble_unit_test(test_low_power_prf
  SOURCE test_low_power.c
  SOURCES
    pebble/src/core/low_power.c
  DEFINES
    CONFIG_MFG_MODE
    CONFIG_SHELL_PRF
)

pebble_unit_test(test_idle_cpu_stats
  SOURCES
    pebble/src/core/idle.c
)
