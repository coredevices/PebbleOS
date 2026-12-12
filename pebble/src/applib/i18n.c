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

void app_i18n_get(const char *locale, const char *string, char *buffer, size_t length) {
  if (length == 0) {
    // Nothing fits, and buffer[length - 1] below would wrap to an OOB write.
    return;
  }
  const char *system_locale = app_get_system_locale();
  if (strncmp(locale, system_locale, PBL_I18N_LOCALE_LEN) != 0) {
    strncpy(buffer, string, length);
    buffer[length - 1] = '\0';
  } else {
    sys_i18n_get_with_buffer(string, buffer, length);
  }
}
