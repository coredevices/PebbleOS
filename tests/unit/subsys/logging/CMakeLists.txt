# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_log_flash
  SOURCES
    subsys/logging/backends/flash_storage.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pbl_unit_test(test_log_modules
  SOURCES
    subsys/logging/logging.c
    subsys/logging/frontend.c
    tests/unit/subsys/logging/runtime_module_peer.c
    tests/unit/subsys/logging/static_module_peer.c
  DEFINES CONFIG_DEFAULT_LOG_LEVEL=100 CONFIG_LOG_BOOT_BUFFER_SIZE=256
          CONFIG_TEST_RUNTIME_LOG_LEVEL=100 CONFIG_TEST_RUNTIME_LOG_LEVEL_RUNTIME=1
)

pbl_unit_test(test_log_uart
  SOURCES
    subsys/logging/backends/uart.c
  DEFINES
    CONFIG_LOG_BACKEND_UART_LEVEL=200
    CONFIG_LOG_TASK_PREFIX
)

pbl_unit_test(test_log_uart_no_prefix
  SOURCE test_log_uart.c
  SOURCES
    subsys/logging/backends/uart.c
  DEFINES
    CONFIG_LOG_BACKEND_UART_LEVEL=200
)

pbl_unit_test(test_log_flash_backend
  SOURCES
    subsys/logging/backends/flash.c
  DEFINES
    CONFIG_LOG_BACKEND_FLASH_LEVEL=200
)
