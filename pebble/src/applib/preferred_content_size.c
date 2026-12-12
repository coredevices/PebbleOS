/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <pebble/applib/preferred_content_size.h>
#include <pebble/shell/system_theme.h>

PBL_SYSCALL(PreferredContentSize, preferred_content_size) {
  return system_theme_get_content_size();
}
