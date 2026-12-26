# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_recognizer
  SOURCES
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
)

pebble_unit_test(test_recognizer_manager
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_tap
  SOURCES
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_pan
  SOURCES
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_swipe
  SOURCES
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_recognizer_competition
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_recognizer_lifecycle
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/ui/window_manager.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/tests/unit/ui/recognizer/test_recognizer_impl.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_touch_nav
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)
