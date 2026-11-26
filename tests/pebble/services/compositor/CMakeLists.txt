# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_compositor
  SOURCES
    pebble/applib/graphics/gtypes.c
    pebble/services/compositor/compositor.c
  OVERRIDES dummy_board
)

pbl_clar_test(test_compositor_display
  SOURCES
    drivers/base/device.c
    drivers/display/display.c
    pebble/services/compositor/compositor_display.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_DISPLAY_LOG_LEVEL=0
    CONFIG_DISPLAY_UPDATE_TIMEOUT_MS=200
    CONFIG_BOARD_DISPLAY_CORNERS=1
  OVERRIDES dummy_board
)
