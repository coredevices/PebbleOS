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

pebble_unit_test(test_event_loop
  SOURCES
    pebble/kernel/event_loop.c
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
    pebble/kernel/pebble_tasks.c
  DEFINES CONFIG_KERNEL_MAX_THREADS=12
)

pebble_unit_test(test_system_message
  SOURCES
    pebble/kernel/system_message.c
)

pebble_unit_test(test_system_versions
  SOURCES
    pebble/kernel/system_versions.c
  DEFINES
    CONFIG_SERVICE_ACTIVITY
    CONFIG_SERVICE_BLOB_DB
)

pebble_unit_test(test_factory_reset
  SOURCES
    pebble/kernel/util/factory_reset.c
  DEFINES CONFIG_SERVICE_BLOB_DB
)

pebble_unit_test(test_fw_reset
  SOURCES
    pebble/kernel/util/fw_reset.c
)

pebble_unit_test(test_low_power
  SOURCES
    pebble/kernel/low_power.c
)

pebble_unit_test(test_low_power_prf
  SOURCE test_low_power.c
  SOURCES
    pebble/kernel/low_power.c
  DEFINES
    CONFIG_MFG_MODE
    CONFIG_SHELL_PRF
)

pebble_unit_test(test_idle_cpu_stats
  SOURCES
    pebble/kernel/util/idle.c
)
