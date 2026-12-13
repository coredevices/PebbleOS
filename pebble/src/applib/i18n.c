/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <pebble/applib/i18n.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscall/syscall.h>

const char *app_get_system_locale(void) {
  LocaleInfo *info = app_state_get_locale_info();
  sys_i18n_get_locale(info->sys_locale);
  return info->sys_locale;
}
