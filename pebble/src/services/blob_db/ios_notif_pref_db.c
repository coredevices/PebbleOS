/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/settings/settings.h>
#include <pbl/util/testing.h>
#include <pbl/util/units.h>

#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/blob_db/sync.h>
#include <pebble/services/blob_db/sync_util.h>
#include <pebble/services/blob_db/util.h>
#include <pebble/services/timeline/attributes_actions.h>

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

PBL_T_STATIC const char *iOS_NOTIF_PREF_DB_FILE_NAME = "/iosnotifprefdb";
PBL_T_STATIC const int iOS_NOTIF_PREF_MAX_SIZE = PBL_KIB(32);

typedef struct PBL_PACKED {
  uint32_t flags;
  uint8_t num_attributes;
  uint8_t num_actions;
  uint8_t data[]; // Serialized attributes followed by serialized actions
} SerializedNotifPrefs;

static PBL_MUTEX_DEFINE(s_mutex);

static int prv_file_open_and_lock(struct pbl_settings_file *file) {
  return blob_db_util_settings_open(&s_mutex, file, iOS_NOTIF_PREF_DB_FILE_NAME,
                                    iOS_NOTIF_PREF_MAX_SIZE, PBL_KIB(4));
}

static void prv_file_close_and_unlock(struct pbl_settings_file *file) {
  blob_db_util_settings_close(&s_mutex, file);
}

//! Assumes the file is opened and locked
static int prv_save_serialized_prefs(struct pbl_settings_file *file, const void *key,
                                     size_t key_len, const void *val, size_t val_len) {
  // Invert flags before writing to flash
  ((SerializedNotifPrefs *)val)->flags = ~(((SerializedNotifPrefs *)val)->flags);

  return pbl_settings_set(file, key, key_len, val, val_len);
}

//! Assumes the file is opened and locked
static int prv_read_serialized_prefs(struct pbl_settings_file *file, const void *key,
                                     size_t key_len, void *val_out, size_t val_out_len) {
  int rv = pbl_settings_get(file, key, key_len, val_out, val_out_len);

  // The flags for inverted before writing, revert them back
  ((SerializedNotifPrefs *)val_out)->flags = ~(((SerializedNotifPrefs *)val_out)->flags);

  return rv;
}

//! Returns the length of the data
//! When done with the prefs, call prv_free_serialized_prefs()
static int prv_get_serialized_prefs(struct pbl_settings_file *file, const uint8_t *app_id,
                                    int key_len, SerializedNotifPrefs **prefs_out) {
  const unsigned prefs_len = pbl_settings_get_len(file, app_id, key_len);
  if (prefs_len < sizeof(SerializedNotifPrefs)) {
    return 0;
  }

  *prefs_out = pbl_zalloc(prefs_len);
  if (!*prefs_out) {
    return 0;
  }

  int rv = prv_read_serialized_prefs(file, app_id, key_len, (void *)*prefs_out, prefs_len);
  if (rv != 0) {
    pbl_free(*prefs_out);
    return 0;
  }

  return (prefs_len - sizeof(SerializedNotifPrefs));
}

static void prv_free_serialized_prefs(SerializedNotifPrefs *prefs) {
  pbl_free(prefs);
}

iOSNotifPrefs *ios_notif_pref_db_get_prefs(const uint8_t *app_id, int key_len) {
  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return 0;
  }

  if (!pbl_settings_exists(&file, app_id, key_len)) {
    char buffer[key_len + 1];
    strncpy(buffer, (const char *)app_id, key_len);
    buffer[key_len] = '\0';
    PBL_LOG_DBG("No prefs found for <%s>", buffer);
    prv_file_close_and_unlock(&file);
    return nullptr;
  }

  SerializedNotifPrefs *serialized_prefs = nullptr;
  const int serialized_prefs_data_len =
      prv_get_serialized_prefs(&file, app_id, key_len, &serialized_prefs);
  prv_file_close_and_unlock(&file);

  if (!serialized_prefs) {
    // Record was undersized, unreadable, or allocation failed.
    return nullptr;
  }

  size_t string_alloc_size;
  uint8_t attributes_per_action[PBL_MAX(serialized_prefs->num_actions, 1)];
  bool r = attributes_actions_parse_serial_data(
      serialized_prefs->num_attributes, serialized_prefs->num_actions, serialized_prefs->data,
      serialized_prefs_data_len, &string_alloc_size, attributes_per_action);
  if (!r) {
    char buffer[key_len + 1];
    strncpy(buffer, (const char *)app_id, key_len);
    buffer[key_len] = '\0';
    PBL_LOG_ERR("Could not parse serial data for <%s>", buffer);
    prv_free_serialized_prefs(serialized_prefs);
    return nullptr;
  }

  const size_t alloc_size = attributes_actions_get_required_buffer_size(
      serialized_prefs->num_attributes, serialized_prefs->num_actions, attributes_per_action,
      string_alloc_size);

  iOSNotifPrefs *notif_prefs = pbl_zalloc_check(sizeof(iOSNotifPrefs) + alloc_size);

  uint8_t *buffer = (uint8_t *)notif_prefs + sizeof(iOSNotifPrefs);
  uint8_t *const buf_end = buffer + alloc_size;

  attributes_actions_init(&notif_prefs->attr_list, &notif_prefs->action_group, &buffer,
                          serialized_prefs->num_attributes, serialized_prefs->num_actions,
                          attributes_per_action);

  if (!attributes_actions_deserialize(&notif_prefs->attr_list, &notif_prefs->action_group, buffer,
                                      buf_end, serialized_prefs->data, serialized_prefs_data_len)) {
    char buffer[key_len + 1];
    strncpy(buffer, (const char *)app_id, key_len);
    buffer[key_len] = '\0';
    PBL_LOG_ERR("Could not deserialize data for <%s>", buffer);
    prv_free_serialized_prefs(serialized_prefs);
    pbl_free(notif_prefs);
    return nullptr;
  }

  prv_free_serialized_prefs(serialized_prefs);
  return notif_prefs;
}

void ios_notif_pref_db_free_prefs(iOSNotifPrefs *prefs) {
  pbl_free(prefs);
}

int ios_notif_pref_db_store_prefs(const uint8_t *app_id, int length, AttributeList *attr_list,
                                  TimelineItemActionGroup *action_group) {
  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }

  size_t payload_size = attributes_actions_get_serialized_payload_size(attr_list, action_group);
  size_t serialized_prefs_size = sizeof(SerializedNotifPrefs) + payload_size;
  SerializedNotifPrefs *new_prefs = pbl_zalloc_check(serialized_prefs_size);
  *new_prefs = (SerializedNotifPrefs){
    .num_attributes = attr_list ? attr_list->num_attributes : 0,
    .num_actions = action_group ? action_group->num_actions : 0,
  };
  attributes_actions_serialize_payload(attr_list, action_group, new_prefs->data, payload_size);

  // Add the new entry to the DB
  rv = prv_save_serialized_prefs(&file, app_id, length, new_prefs, serialized_prefs_size);
  prv_file_close_and_unlock(&file);
  prv_free_serialized_prefs(new_prefs);

  if (rv == 0) {
    char buffer[length + 1];
    strncpy(buffer, (const char *)app_id, length);
    buffer[length] = '\0';
    PBL_LOG_INFO("Added <%s> to the notif pref db", buffer);

    blob_db_sync_record(BlobDBIdiOSNotifPref, app_id, length, pbl_realtime());
  }

  return rv;
}

void ios_notif_pref_db_init(void) {
}

int ios_notif_pref_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  if (key_len == 0 || val_len == 0 || val_len < (int)sizeof(SerializedNotifPrefs)) {
    return -EINVAL;
  }

  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }

  rv = prv_save_serialized_prefs(&file, key, key_len, val, val_len);
  if (rv == 0) {
    char buffer[key_len + 1];
    strncpy(buffer, (const char *)key, key_len);
    buffer[key_len] = '\0';
    PBL_LOG_DBG("iOS notif pref insert <%s>", buffer);

    // All records inserted from the phone are not dirty (the phone is the source of truth)
    rv = pbl_settings_mark_synced(&file, key, key_len);
  }

  prv_file_close_and_unlock(&file);

  return rv;
}

int ios_notif_pref_db_get_len(const uint8_t *key, int key_len) {
  if (key_len == 0) {
    return 0;
  }

  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return 0;
  }

  int length = pbl_settings_get_len(&file, key, key_len);

  prv_file_close_and_unlock(&file);

  return length;
}

int ios_notif_pref_db_narrow_time32(uint8_t *val, int val_len) {
  if (val_len < (int)sizeof(SerializedNotifPrefs)) {
    return val_len;
  }
  const SerializedNotifPrefs *prefs = (const SerializedNotifPrefs *)val;
  return sizeof(SerializedNotifPrefs) +
         attributes_actions_narrow_serialized_times(prefs->num_attributes, prefs->num_actions,
                                                    val + sizeof(SerializedNotifPrefs),
                                                    val_len - sizeof(SerializedNotifPrefs));
}

int ios_notif_pref_db_read(const uint8_t *key, int key_len, uint8_t *val_out, int val_out_len) {
  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }

  rv = prv_read_serialized_prefs(&file, key, key_len, val_out, val_out_len);

  prv_file_close_and_unlock(&file);

  return rv;
}

int ios_notif_pref_db_delete(const uint8_t *key, int key_len) {
  if (key_len == 0) {
    return -EINVAL;
  }

  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }

  rv = pbl_settings_delete(&file, key, key_len);

  prv_file_close_and_unlock(&file);

  return rv;
}

int ios_notif_pref_db_flush(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  int rv = pbl_fs_unlink(iOS_NOTIF_PREF_DB_FILE_NAME);
  pbl_mutex_unlock(&s_mutex);
  return rv;
}

int ios_notif_pref_db_compact(void) {
  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_compact(&file);
  prv_file_close_and_unlock(&file);
  return rv;
}

int ios_notif_pref_db_is_dirty(bool *is_dirty_out) {
  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }

  *is_dirty_out = false;
  pbl_settings_each(&file, sync_util_is_dirty_cb, is_dirty_out);

  prv_file_close_and_unlock(&file);

  return rv;
}

BlobDBDirtyItem *ios_notif_pref_db_get_dirty_list(void) {
  struct pbl_settings_file file;
  if (prv_file_open_and_lock(&file) != 0) {
    return nullptr;
  }

  BlobDBDirtyItem *dirty_list = nullptr;
  pbl_settings_each(&file, sync_util_build_dirty_list_cb, &dirty_list);

  prv_file_close_and_unlock(&file);

  return dirty_list;
}

int ios_notif_pref_db_mark_synced(const uint8_t *key, int key_len) {
  if (key_len == 0) {
    return -EINVAL;
  }

  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return rv;
  }

  rv = pbl_settings_mark_synced(&file, key, key_len);

  prv_file_close_and_unlock(&file);

  return rv;
}

// ----------------------------------------------------------------------------------------------
#if UNITTEST
uint32_t ios_notif_pref_db_get_flags(const uint8_t *app_id, int key_len) {
  struct pbl_settings_file file;
  int rv = prv_file_open_and_lock(&file);
  if (rv != 0) {
    return 0;
  }

  SerializedNotifPrefs *prefs = nullptr;
  prv_get_serialized_prefs(&file, app_id, key_len, &prefs);
  uint32_t flags = prefs->flags;
  prv_free_serialized_prefs(prefs);
  prv_file_close_and_unlock(&file);
  return flags;
}
#endif

#ifdef CONFIG_SHELL
#include <pbl/shell/shell.h>

static bool prv_print_notif_pref_db(struct pbl_settings_file *file,
                                    struct pbl_settings_record *info, void *context) {
  const struct pbl_shell *sh = context;
  char app_id[64];
  pbl_settings_read_key(file, app_id, info->key_len);
  app_id[info->key_len] = '\0';
  pbl_shell_print(sh, "%s", app_id);

  pbl_shell_print(sh, "Dirty: %s", info->dirty ? "Yes" : "No");
  pbl_shell_print(sh, "Last modified: %" PRId64, (int64_t)info->last_modified);

  SerializedNotifPrefs *serialized_prefs = nullptr;
  prv_get_serialized_prefs(file, (uint8_t *)app_id, info->key_len, &serialized_prefs);
  if (!serialized_prefs) {
    pbl_shell_error(sh, "failed to read prefs");
    pbl_shell_print(sh, "%s", "");
    return true;
  }
  pbl_shell_print(sh, "Attributes: %d,  Actions: %d", serialized_prefs->num_attributes,
                  serialized_prefs->num_actions);

  prv_free_serialized_prefs(serialized_prefs);
  pbl_shell_print(sh, "%s", "");
  return true;
}

static int prv_cmd_prefs(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_settings_file file;
  if (prv_file_open_and_lock(&file) != 0) {
    pbl_shell_error(sh, "failed to open the database");
    return -EIO;
  }

  pbl_settings_each(&file, prv_print_notif_pref_db, (void *)sh);

  prv_file_close_and_unlock(&file);
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_notif, prefs, nullptr, "Dump the notification preferences", prv_cmd_prefs,
                     0, 0);
#endif
