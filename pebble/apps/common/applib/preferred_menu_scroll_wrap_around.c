/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/preferred_menu_scroll_wrap_around.h>
#include <pebble/syscalls.h>

bool preferred_menu_scroll_wrap_around(void) {
  return sys_shell_prefs_get_menu_scroll_wrap_around_enable();
}
