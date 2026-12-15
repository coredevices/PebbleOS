/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/bluetooth/bond.h>
#include <pbl/fs/fs.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/settings/settings.h>
#include <pbl/util/units.h>

#include <pebble/services/blob_db/faithful.h>

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

#define FILE_NAME "/blob_db_state"
#define FILE_SIZE PBL_KIB(1)

#define LEGACY_FILE_NAME "/gap_bonding_db"
#define LEGACY_FILE_SIZE PBL_KIB(4)

static const char s_key[] = "faithful";
// With its terminator.
static const char s_legacy_key[] = "IS_UNFAITHFUL";

static PBL_MUTEX_DEFINE(s_mutex);

// The state was kept with the bondings, whose file Bluetooth settings delete once migrated.
// s_mutex must be held and file open.
static void prv_migrate(struct pbl_settings_file *file) {
  struct pbl_settings_file legacy;
  struct pbl_fs_dirent entry;
  uint8_t unfaithful;
  uint8_t value;
  int ret;

  if (pbl_settings_exists(file, s_key, strlen(s_key)) ||
      pbl_fs_stat(LEGACY_FILE_NAME, &entry) != 0) {
    return;
  }

  if (pbl_settings_open(&legacy, LEGACY_FILE_NAME, LEGACY_FILE_SIZE) != 0) {
    return;
  }
  ret = pbl_settings_get(&legacy, s_legacy_key, sizeof(s_legacy_key), &unfaithful,
                         sizeof(unfaithful));
  pbl_settings_close(&legacy);
  if (ret != 0) {
    return;
  }

  value = (unfaithful == 0U) ? 1U : 0U;
  ret = pbl_settings_set(file, s_key, strlen(s_key), &value, sizeof(value));
  if (ret != 0) {
    PBL_LOG_ERR("Could not migrate the faithfulness (%d)", ret);
  }
}

bool blob_db_is_faithful(void) {
  struct pbl_settings_file file;
  uint8_t value = 0U;

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (pbl_settings_open(&file, FILE_NAME, FILE_SIZE) == 0) {
    prv_migrate(&file);
    if (pbl_settings_get(&file, s_key, strlen(s_key), &value, sizeof(value)) != 0) {
      value = 0U;
    }
    pbl_settings_close(&file);
  }
  pbl_mutex_unlock(&s_mutex);

  return value == 1U;
}

void blob_db_set_faithful(bool faithful) {
  const uint8_t value = faithful;
  struct pbl_settings_file file;
  int ret;

  PBL_LOG_INFO("Marking the watch as %s", faithful ? "faithful" : "unfaithful");

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  ret = pbl_settings_open(&file, FILE_NAME, FILE_SIZE);
  if (ret == 0) {
    ret = pbl_settings_set(&file, s_key, strlen(s_key), &value, sizeof(value));
    pbl_settings_close(&file);
  }
  pbl_mutex_unlock(&s_mutex);

  if (ret != 0) {
    PBL_LOG_ERR("Could not store the faithfulness (%d)", ret);
  }
}

// Only one bond is kept, so a new one means a new phone.
static void prv_bond_added(const struct pbl_bt_bond_info *info) {
  blob_db_set_faithful(false);
}

PBL_BT_BOND_LISTENER_DEFINE(blob_db_faithful, .added = prv_bond_added);
