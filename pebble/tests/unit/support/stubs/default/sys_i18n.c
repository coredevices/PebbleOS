/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/compiler.h>

#include <pebble/applib/i18n.h>

void PBL_WEAK sys_i18n_get_with_buffer(const char *string, char *buffer, size_t length) {
  pbl_i18n_get_with_buffer(string, buffer, length);
}

size_t PBL_WEAK sys_i18n_get_length(const char *string) {
  return pbl_i18n_get_length(string);
}

void PBL_WEAK sys_i18n_get_locale(char *buf) {
  strncpy(buf, "en_US", PBL_I18N_LOCALE_LEN);
}

const char *PBL_WEAK app_get_system_locale(void) {
  return "en_US";
}
