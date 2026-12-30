# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_system_theme
  SOURCES
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
  FUZZ
)

add_subdirectory(normal)
