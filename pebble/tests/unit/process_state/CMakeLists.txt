# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_app_state
  SOURCES
    pebble/apps/common/process_state/app_state/app_state.c
  DEFINES
    CONFIG_SERVICE_APP_GLANCES
    CONFIG_TOUCH
)

pebble_unit_test(test_worker_state
  SOURCES
    pebble/apps/common/process_state/worker_state/worker_state.c
  DEFINES CONFIG_WORKER_RAM_RUNTIME_SIZE=4096
)
