/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>

#include <pebble/resource/resource_storage.h>
#include <pebble/services/process_management/app_file.h>

void app_file_name_make(char *restrict buffer, size_t buffer_len, AppInstallId app_id,
                        const char *restrict suffix, size_t suffix_len) {
  PBL_ASSERTN(buffer_len > APP_FILE_NAME_PREFIX_LENGTH + suffix_len);

  buffer[0] = '@';

  uint32_t unsigned_id = (uint32_t)app_id;
  for (int i = 8; i >= 1; --i) {
    uint8_t nybble = unsigned_id & 0xf;
    if (nybble < 0xa) {
      buffer[i] = '0' + nybble;
    } else {
      buffer[i] = 'a' + (nybble - 0xa);
    }
    unsigned_id >>= 4;
  }

  buffer[9] = '/';

  memcpy(&buffer[10], suffix, suffix_len);
  buffer[APP_FILE_NAME_PREFIX_LENGTH + suffix_len] = '\0';
}

void app_file_path_make(char *restrict buffer, size_t buffer_len, AppInstallId app_id,
                        const char *restrict suffix, size_t suffix_len) {
  const size_t dir_len = strlen(APP_FILE_DIR);
  PBL_ASSERTN(buffer_len > dir_len);

  memcpy(buffer, APP_FILE_DIR, dir_len);
  app_file_name_make(buffer + dir_len, buffer_len - dir_len, app_id, suffix, suffix_len);
}

//! Checks whether the given filename is an app file.
bool is_app_file_name(const char *filename) {
  bool answer = true;
  answer = answer && strlen(filename) > APP_FILE_NAME_PREFIX_LENGTH;
  answer = answer && filename[0] == '@' && filename[9] == '/';
  for (int i = 1; answer && i <= 8; ++i) {
    char c = filename[i];
    answer = answer && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
  }
  return answer;
}

//! Checks whether the given filename is an app resource file (suffix = "res")
bool is_app_resource_file_name(const char *filename) {
  return is_app_file_name(filename) &&
         !strcmp(filename + APP_FILE_NAME_PREFIX_LENGTH, APP_RESOURCES_FILENAME_SUFFIX);
}

//! Parses an app-file name to get the AppInstallId.
//! Assumes the file is indeed an app-file
AppInstallId app_file_parse_app_id(const char *filename) {
  return (AppInstallId)strtol(filename + 1, nullptr, 16); // + 1 to skip the initial '@'
}

//! Parses an app-file name to get the AppInstallId.
//!
//! @returns INSTALL_ID_INVALID if the filename is not an app-file.
AppInstallId app_file_get_app_id(const char *filename) {
  if (!is_app_file_name(filename)) {
    return INSTALL_ID_INVALID;
  }
  return app_file_parse_app_id(filename);
}
