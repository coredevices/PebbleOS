/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "api.h"

#include <pbl/kernel/mutex.h>
#include <pbl/settings/settings.h>

/**
 * @defgroup services_blob_db_util Utilities
 * @ingroup services_blob_db
 * @brief BlobDB helpers.
 * @{
 */

/**
 * @brief Free a dirty list.
 *
 * @param dirty_list List head, must not be NULL.
 */
void blob_db_util_free_dirty_list(BlobDBDirtyItem *dirty_list);

/**
 * @brief Lock a database and open its growable settings file.
 *
 * The mutex is left unlocked on error.
 *
 * @param mutex Database mutex.
 * @param file Settings file to open.
 * @param name File name.
 * @param max_used_space Maximum space used by the file, in bytes.
 * @param grow_size Size by which the file grows, in bytes.
 * @return 0 on success, negative errno on error.
 */
static inline int blob_db_util_settings_open(struct pbl_mutex *mutex,
                                             struct pbl_settings_file *file, const char *name,
                                             int max_used_space, int grow_size) {
  int rv;

  pbl_mutex_lock(mutex, PBL_FOREVER);
  rv = pbl_settings_open_growable(file, name, max_used_space, grow_size);
  if (rv != 0) {
    pbl_mutex_unlock(mutex);
  }

  return rv;
}

/**
 * @brief Close a settings file opened with blob_db_util_settings_open() and unlock the database.
 *
 * @param mutex Database mutex.
 * @param file Settings file to close.
 */
static inline void blob_db_util_settings_close(struct pbl_mutex *mutex,
                                               struct pbl_settings_file *file) {
  pbl_settings_close(file);
  pbl_mutex_unlock(mutex);
}

/** @} */
