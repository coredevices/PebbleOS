# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_system_applib_state
  SOURCES
    pebble/apps/common/core/system_applib_state.c
)

pebble_unit_test(test_pp
  SOURCES
    pebble/apps/common/core/pp.c
    subsys/pp/session.c
    subsys/pp/send_queue.c
  INCLUDES subsys/pp
  DEFINES
    CONFIG_PP_LOG_LEVEL=0
)

pebble_unit_test(test_rand
  MODULES rand
)

pebble_unit_test(test_main_queue
  SOURCES
    pebble/apps/common/core/main_queue.c
)

pebble_unit_test(test_event_loop
  SOURCES
    pebble/apps/common/core/event_loop.c
  DEFINES
    CONFIG_APP_SCALING
    CONFIG_SENSOR_MAG
    CONFIG_SERVICE_STATIONARY_MODE
    CONFIG_TOUCH
)

pebble_unit_test(test_pebble_tasks
  SOURCES
    pebble/apps/common/core/pebble_tasks.c
  DEFINES CONFIG_KERNEL_MAX_THREADS=12
)

pebble_unit_test(test_low_power
  SOURCES
    pebble/apps/common/core/low_power.c
  DEFINES CONFIG_LOW_POWER_MODE
)

pebble_unit_test(test_low_power_prf
  SOURCE test_low_power.c
  SOURCES
    pebble/apps/common/core/low_power.c
  DEFINES
    CONFIG_LOW_POWER_MODE
    CONFIG_SHELL_RECOVERY
)

pebble_unit_test(test_low_power_disabled
  SOURCE test_low_power.c
  SOURCES
    pebble/apps/common/core/low_power.c
)

pebble_unit_test(test_idle_cpu_stats
  SOURCES
    pebble/apps/common/core/idle.c
)
