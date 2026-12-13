/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/shell/system_theme_style.h>

// As the application's, through what tests override
PBL_WEAK const SystemThemeMenuCellStyle *system_theme_get_menu_cell_style(
    PreferredContentSize size) {
  return &system_theme_get_style_for_size(size)->menu_cell;
}
