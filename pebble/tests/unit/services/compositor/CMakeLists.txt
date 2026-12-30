# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_compositor
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/apps/common/services/compositor/compositor.c
  FUZZ
)

pebble_unit_test(test_compositor_display
  SOURCES
    drivers/base/device.c
    drivers/display/display.c
    pebble/apps/common/services/compositor/compositor_display.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_DISPLAY_LOG_LEVEL=0
    CONFIG_DISPLAY_UPDATE_TIMEOUT_MS=200
    COMPOSITOR_DISPLAY_CORNERS=3,1
)

pebble_unit_test(test_compositor_round_transitions
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/apps/common/services/compositor/default/compositor_dot_transitions.c
    pebble/apps/common/services/compositor/default/compositor_port_hole_transitions.c
  PLATFORMS gabbro
)
