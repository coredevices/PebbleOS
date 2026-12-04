/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/settings/settings.h>
#include <pbl/util/math.h>
#include <pbl/util/units.h>
#include <pbl/util/uuid.h>

#include <pebble/services/app_fetch_endpoint.h>
#include <pebble/services/blob_db/app_db.h>
#include <process_management/app_install_manager_private.h>

#ifdef CONFIG_SERVICE_MIC_CAPTURE
#include <pebble/services/mic_capture.h>
#endif
#ifdef CONFIG_SERVICE_ACTIVITY
#include <pebble/services/activity/health_permission.h>
#endif

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

#define SETTINGS_FILE_NAME "/appdb"
// Holds about ~150 app metadata blobs
#define SETTINGS_FILE_SIZE PBL_KIB(20)

#define FIRST_VALID_INSTALL_ID (INSTALL_ID_INVALID + 1)

static AppInstallId s_next_unique_flash_app_id;

static struct {
  struct pbl_settings_file settings_file;
  struct pbl_mutex mutex;
} s_app_db;

//! An app can check the alarm permissions once per alarm while enumerating, so cache the bits.
static PBL_MUTEX_DEFINE(s_alarm_permission_mutex);
static Uuid s_alarm_permission_uuid;
static bool s_alarm_permission_valid;
static uint32_t s_alarm_permission_bits;

static void prv_alarm_permission_invalidate(const Uuid *uuid) {
  pbl_mutex_lock(&s_alarm_permission_mutex, PBL_FOREVER);
  if (!uuid || (s_alarm_permission_valid && uuid_equal(uuid, &s_alarm_permission_uuid))) {
    s_alarm_permission_valid = false;
  }
  pbl_mutex_unlock(&s_alarm_permission_mutex);
}

//////////////////////
// Settings helpers
//////////////////////

struct AppDBInitData {
  AppInstallId max_id;
  uint32_t num_apps;
};

static int prv_lock_mutex_and_open_file(void) {
  pbl_mutex_lock(&s_app_db.mutex, PBL_FOREVER);
  int rv = pbl_settings_open_growable(&s_app_db.settings_file, SETTINGS_FILE_NAME,
                                      SETTINGS_FILE_SIZE, PBL_KIB(4));
  if (rv != 0) {
    pbl_mutex_unlock(&s_app_db.mutex);
  }
  return rv;
}

static void prv_close_file_and_unlock_mutex(void) {
  pbl_settings_close(&s_app_db.settings_file);
  pbl_mutex_unlock(&s_app_db.mutex);
}

static bool prv_entry_len_valid(size_t len) {
  return len == APP_DB_LEGACY_ENTRY_SIZE || len == sizeof(AppDBEntry);
}

// Records stay at the legacy size, which older firmware copies into its AppDBEntry unchecked, so
// the permissions live in their own record keyed by the app's UUID. Older firmware skips it, as
// its key isn't an AppInstallId.
static uint32_t prv_read_permissions(struct pbl_settings_file *file, const Uuid *uuid) {
  uint32_t permissions;
  if (pbl_settings_get(file, uuid, sizeof(*uuid), &permissions, sizeof(permissions)) != 0) {
    return 0;
  }
  return permissions;
}

static int prv_write_permissions(struct pbl_settings_file *file, const Uuid *uuid,
                                 uint32_t permissions) {
  if (permissions) {
    return pbl_settings_set(file, uuid, sizeof(*uuid), &permissions, sizeof(permissions));
  }
  if (pbl_settings_exists(file, uuid, sizeof(*uuid))) {
    return pbl_settings_delete(file, uuid, sizeof(*uuid));
  }
  return 0;
}

static int prv_read_entry(struct pbl_settings_file *file, AppInstallId id, AppDBEntry *entry) {
  memset(entry, 0, sizeof(*entry));
  const int len = pbl_settings_get_len(file, &id, sizeof(id));
  if (!len)
    return -ENOENT;
  if (!prv_entry_len_valid(len))
    return -EINVAL;
  // Reads only the legacy part, as records written before the permissions moved can be longer.
  // The permissions are a separate lookup, done only where they're needed.
  return pbl_settings_get(file, &id, sizeof(id), entry, APP_DB_LEGACY_ENTRY_SIZE);
}

//! A null uuid means every app's permissions changed.
static void prv_permissions_changed(const Uuid *uuid, uint32_t permissions) {
  prv_alarm_permission_invalidate(uuid);
#ifdef CONFIG_SERVICE_MIC_CAPTURE
  mic_capture_service_handle_permission_changed(uuid,
                                                (permissions & APP_DB_PERMISSION_MICROPHONE) != 0);
#endif
#ifdef CONFIG_SERVICE_ACTIVITY
  health_permission_handle_changed(uuid);
#endif
}

static int prv_cancel_app_fetch(AppInstallId app_id) {
  if (pebble_task_get_current() == PebbleTask_SysWorkq) {
    // if we are on kernel_bg, we can go ahead and cancel the app fetch instantly
    app_fetch_cancel_from_sys_work(app_id);
    return 0;
  } else {
    // ignore the deletion and send back a failure message. The phone will retry later.
    return -EBUSY;
  }
}

//! pbl_settings_each_cb_t function is used to iterate over all keys and find the largest
//! AppInstallId currently being using.
static bool prv_each_inspect_ids(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                 void *context) {
  // check entry is valid
  if (!prv_entry_len_valid(info->val_len) || info->key_len != sizeof(AppInstallId)) {
    return true; // continue iterating
  }

  struct AppDBInitData *data = context;

  AppInstallId app_id;
  pbl_settings_read_key(file, (uint8_t *)&app_id, sizeof(AppInstallId));

  data->max_id = PBL_MAX(data->max_id, app_id);
  data->num_apps++;

  return true; // continue iterating
}

struct UuidFilterData {
  Uuid uuid;
  AppInstallId found_id;
};

//! pbl_settings_each_cb_t function is used to iterate over all entries and search for
//! the particular entry with the given UUID. If one is found, it will set the uuid_data->found_id
//! to a value other than INSTALL_ID_INVALID
static bool prv_db_filter_app_id(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                 void *context) {
  // check entry is valid
  if (!prv_entry_len_valid(info->val_len) || info->key_len != sizeof(AppInstallId)) {
    return true; // continue iterating
  }

  struct UuidFilterData *uuid_data = (struct UuidFilterData *)context;

  AppInstallId app_id;
  AppDBEntry entry = {0};
  pbl_settings_read_key(file, (uint8_t *)&app_id, info->key_len);
  pbl_settings_read_val(file, (uint8_t *)&entry, APP_DB_LEGACY_ENTRY_SIZE);

  if (uuid_equal(&uuid_data->uuid, &entry.uuid)) {
    uuid_data->found_id = app_id;
    return false; // stop iterating
  }
  return true; // continue iterating
}

//! Retrieves the AppInstallId for a given UUID using the struct pbl_settings_file that is already
//! open.
//! @note Requires holding the lock already
static AppInstallId prv_find_install_id_for_uuid(struct pbl_settings_file *file, const Uuid *uuid) {
  // used when iterating through all entries in our database.
  struct UuidFilterData filter_data = {
    .found_id = INSTALL_ID_INVALID,
    .uuid = *uuid,
  };

  pbl_settings_each(file, prv_db_filter_app_id, (void *)&filter_data);
  return filter_data.found_id;
}

/////////////////////////
// App DB Specific API
/////////////////////////

AppInstallId app_db_get_install_id_for_uuid(const Uuid *uuid) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }

  AppInstallId app_id = prv_find_install_id_for_uuid(&s_app_db.settings_file, uuid);

  prv_close_file_and_unlock_mutex();
  return app_id;
}

///////////////////////////
// App DB API
///////////////////////////

static int prv_read_entry_for_uuid(const Uuid *uuid, AppDBEntry *entry, bool with_permissions) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  AppInstallId app_id = prv_find_install_id_for_uuid(&s_app_db.settings_file, uuid);
  if (app_id == INSTALL_ID_INVALID) {
    rv = -ENOENT;
  } else {
    rv = prv_read_entry(&s_app_db.settings_file, app_id, entry);
    if ((rv == 0) && with_permissions) {
      entry->permissions = prv_read_permissions(&s_app_db.settings_file, uuid);
    }
  }
  prv_close_file_and_unlock_mutex();
  return rv;
}

//! Fills an AppDBEntry for a given UUID, uniform with `app_db_get_app_entry_for_install_id`
int app_db_get_app_entry_for_uuid(const Uuid *uuid, AppDBEntry *entry) {
  return prv_read_entry_for_uuid(uuid, entry, false /* with_permissions */);
}

int app_db_get_app_entry_for_install_id(AppInstallId app_id, AppDBEntry *entry) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }

  rv = prv_read_entry(&s_app_db.settings_file, app_id, entry);

  prv_close_file_and_unlock_mutex();
  return rv;
}

bool app_db_exists_install_id(AppInstallId app_id) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }

  bool exists =
      pbl_settings_exists(&s_app_db.settings_file, (uint8_t *)&app_id, sizeof(AppInstallId));

  prv_close_file_and_unlock_mutex();
  return exists;
}

typedef struct {
  AppDBEnumerateCb cb;
  void *data;
  AppDBEntry *entry_buf;
} EnumerateData;

static bool prv_enumerate_entries(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                  void *context) {
  // check entry is valid
  if (!prv_entry_len_valid(info->val_len) || info->key_len != sizeof(AppInstallId)) {
    return true; // continue iteration
  }

  EnumerateData *cb_data = (EnumerateData *)context;

  AppInstallId id;
  pbl_settings_read_key(file, (uint8_t *)&id, info->key_len);
  // The permissions record can't be read while iterating; callers don't need it
  memset(cb_data->entry_buf, 0, sizeof(*cb_data->entry_buf));
  pbl_settings_read_val(file, (uint8_t *)cb_data->entry_buf, APP_DB_LEGACY_ENTRY_SIZE);

  // check return value
  cb_data->cb(id, cb_data->entry_buf, cb_data->data);

  return true; // continue iteration
}

void app_db_enumerate_entries(AppDBEnumerateCb cb, void *data) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return;
  }

  AppDBEntry *db_entry = pbl_malloc_check(sizeof(AppDBEntry));

  EnumerateData cb_data = {
    .cb = cb,
    .data = data,
    .entry_buf = db_entry,
  };
  pbl_settings_each(&s_app_db.settings_file, prv_enumerate_entries, &cb_data);

  prv_close_file_and_unlock_mutex();
  pbl_free(db_entry);
  return;
}

/////////////////////////
// Blob DB API
/////////////////////////

void app_db_init(void) {
  memset(&s_app_db, 0, sizeof(s_app_db));
  pbl_mutex_init(&s_app_db.mutex);
  prv_alarm_permission_invalidate(nullptr);

  // set to zero to reset unit test static variable.
  s_next_unique_flash_app_id = INSTALL_ID_INVALID;

  // Iterate through all entires and find the one with the highest AppInstallId. The next unique
  // is then one greater than the largest found.
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    pbl_panic();
  }

  struct AppDBInitData data = {};

  pbl_settings_each(&s_app_db.settings_file, prv_each_inspect_ids, &data);

  if (data.max_id == INSTALL_ID_INVALID) {
    s_next_unique_flash_app_id = (INSTALL_ID_INVALID + 1);
  } else {
    s_next_unique_flash_app_id = (data.max_id + 1);
  }

  PBL_LOG_INFO("Found %" PRIu32 " apps. Next ID: %" PRIu32 " ", data.num_apps,
               s_next_unique_flash_app_id);

  prv_close_file_and_unlock_mutex();
}

int app_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  if (!key || !val || key_len != UUID_SIZE || !prv_entry_len_valid(val_len)) {
    return -EINVAL;
  }
  AppDBEntry incoming = {0};
  memcpy(&incoming, val, val_len);
  if (!uuid_equal((const Uuid *)key, &incoming.uuid))
    return -EINVAL;

  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0)
    return rv;

  // Only the extended record speaks for the permissions; a legacy resend, e.g. from an older
  // companion, leaves an existing grant alone
  const bool has_permissions = (val_len == sizeof(AppDBEntry));
  bool new_install = false;
  bool permissions_only = false;
  AppInstallId app_id = prv_find_install_id_for_uuid(&s_app_db.settings_file, (const Uuid *)key);
  if (app_id == INSTALL_ID_INVALID) {
    new_install = true;
    app_id = s_next_unique_flash_app_id++;
  } else {
    // The record carries no binary hash, so a resend of identical metadata may be a rebuilt app
    // and still upgrades. Only an extended record changing just the permissions doesn't.
    AppDBEntry previous;
    if (has_permissions && (prv_read_entry(&s_app_db.settings_file, app_id, &previous) == 0)) {
      permissions_only =
          (memcmp(&previous, &incoming, APP_DB_LEGACY_ENTRY_SIZE) == 0) &&
          (prv_read_permissions(&s_app_db.settings_file, &incoming.uuid) != incoming.permissions);
    }
    if (!permissions_only && app_fetch_in_progress())
      rv = prv_cancel_app_fetch(app_id);
  }

  if ((rv == 0) && !permissions_only) {
    rv = pbl_settings_set(&s_app_db.settings_file, &app_id, sizeof(app_id), &incoming,
                          APP_DB_LEGACY_ENTRY_SIZE);
  }
  if ((rv == 0) && has_permissions) {
    rv = prv_write_permissions(&s_app_db.settings_file, &incoming.uuid, incoming.permissions);
  }
  prv_close_file_and_unlock_mutex();

  if (rv == 0) {
    if (has_permissions) {
      prv_permissions_changed(&incoming.uuid, incoming.permissions);
    }
    // Permission-only updates must not terminate or invalidate the cached app.
    if (!permissions_only) {
      app_install_do_callbacks(new_install ? APP_AVAILABLE : APP_UPGRADED, app_id, nullptr, nullptr,
                               nullptr);
    }
  }
  return rv;
}

int app_db_get_len(const uint8_t *key, int key_len) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }

  PBL_ASSERTN(key_len == 16);

  // should not increment !!!!
  AppInstallId app_id = prv_find_install_id_for_uuid(&s_app_db.settings_file, (Uuid *)key);

  if (app_id == INSTALL_ID_INVALID) {
    rv = 0;
  } else {
    rv = pbl_settings_get_len(&s_app_db.settings_file, (uint8_t *)&app_id, sizeof(AppInstallId));
  }

  prv_close_file_and_unlock_mutex();
  return rv;
}

int app_db_read(const uint8_t *key, int key_len, uint8_t *val_out, int val_len) {
  if (!key || key_len != UUID_SIZE || !val_out || val_len < 0 ||
      (size_t)val_len > sizeof(AppDBEntry)) {
    return -EINVAL;
  }
  AppDBEntry entry;
  const int rv = prv_read_entry_for_uuid((const Uuid *)key, &entry, true /* with_permissions */);
  if (rv == 0)
    memcpy(val_out, &entry, val_len);
  return rv;
}

int app_db_delete(const uint8_t *key, int key_len) {
  if (key_len != UUID_SIZE) {
    return -EINVAL;
  }

  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }

  PBL_ASSERTN(key_len == 16);

  AppInstallId app_id = prv_find_install_id_for_uuid(&s_app_db.settings_file, (Uuid *)key);

  if (app_id == INSTALL_ID_INVALID) {
    rv = -ENOENT;
  } else if (app_fetch_in_progress()) {
    PBL_LOG_WRN("Tried to delete an app that is currently being fetched, %" PRId32, app_id);
    rv = prv_cancel_app_fetch(app_id);
  }

  if (rv == 0) {
    rv = pbl_settings_delete(&s_app_db.settings_file, (uint8_t *)&app_id, sizeof(AppInstallId));
  }
  if (rv == 0) {
    prv_write_permissions(&s_app_db.settings_file, (const Uuid *)key, 0);
  }

  prv_close_file_and_unlock_mutex();

  if (rv == 0) {
    prv_permissions_changed((const Uuid *)key, 0);
    // uuid will be free'd by app_install_manager
    Uuid *uuid_copy = pbl_malloc_check(sizeof(Uuid));
    memcpy(uuid_copy, key, sizeof(Uuid));
    app_install_do_callbacks(APP_REMOVED, app_id, uuid_copy, nullptr, nullptr);
  }

  return rv;
}

int app_db_flush(void) {
  PBL_LOG_WRN("AppDB Flush initiated");

  if (app_fetch_in_progress()) {
    // cancels any app fetch
    int rv = prv_cancel_app_fetch(INSTALL_ID_INVALID);
    if (rv != 0) {
      return rv;
    }
  }

  app_install_do_callbacks(APP_DB_CLEARED, INSTALL_ID_INVALID, nullptr, nullptr, nullptr);

  // let app install manager deal with deleting the cache and removing related timeline pins
  app_install_clear_app_db();

  // remove the settings file
  pbl_mutex_lock(&s_app_db.mutex, PBL_FOREVER);
  pbl_fs_unlink(SETTINGS_FILE_NAME);

  pbl_mutex_unlock(&s_app_db.mutex);
  prv_permissions_changed(nullptr, 0);
  PBL_LOG_WRN("AppDB Flush finished");
  return 0;
}

bool app_db_microphone_granted(const Uuid *uuid) {
  if (!uuid || (prv_lock_mutex_and_open_file() != 0)) {
    return false;
  }
  // The grant record goes with the app, so it alone answers
  const uint32_t permissions = prv_read_permissions(&s_app_db.settings_file, uuid);
  prv_close_file_and_unlock_mutex();
  return (permissions & APP_DB_PERMISSION_MICROPHONE) != 0;
}

bool app_db_health_allowed(const Uuid *uuid) {
  // Unreadable counts as no bits sent, which allows health
  if (!uuid || (prv_lock_mutex_and_open_file() != 0)) {
    return true;
  }
  const uint32_t permissions = prv_read_permissions(&s_app_db.settings_file, uuid);
  prv_close_file_and_unlock_mutex();
  return !(permissions & APP_DB_PERMISSION_HEALTH_ENFORCED) ||
         (permissions & APP_DB_PERMISSION_HEALTH_GRANTED);
}

static bool prv_alarm_permission_granted(const Uuid *uuid, uint32_t permission) {
  if (!uuid) {
    return false;
  }

  pbl_mutex_lock(&s_alarm_permission_mutex, PBL_FOREVER);
  if (s_alarm_permission_valid && uuid_equal(uuid, &s_alarm_permission_uuid)) {
    const uint32_t permissions = s_alarm_permission_bits;
    pbl_mutex_unlock(&s_alarm_permission_mutex);
    return (permissions & permission) != 0;
  }

  uint32_t permissions = 0;
  if (prv_lock_mutex_and_open_file() == 0) {
    permissions = prv_read_permissions(&s_app_db.settings_file, uuid);
    prv_close_file_and_unlock_mutex();
    s_alarm_permission_uuid = *uuid;
    s_alarm_permission_bits = permissions;
    s_alarm_permission_valid = true;
  }
  pbl_mutex_unlock(&s_alarm_permission_mutex);
  return (permissions & permission) != 0;
}

bool app_db_alarm_read_granted(const Uuid *uuid) {
  return prv_alarm_permission_granted(uuid, APP_DB_PERMISSION_ALARM_READ);
}

bool app_db_alarm_write_granted(const Uuid *uuid) {
  return prv_alarm_permission_granted(uuid, APP_DB_PERMISSION_ALARM_WRITE);
}

int app_db_compact(void) {
  int rv = prv_lock_mutex_and_open_file();
  if (rv != 0) {
    return rv;
  }
  rv = pbl_settings_compact(&s_app_db.settings_file);
  prv_close_file_and_unlock_mutex();
  return rv;
}

//////////////////////
// Test functions
//////////////////////

// automated testing and app_install_manager prompt commands
int32_t app_db_check_next_unique_id(void) {
  return s_next_unique_flash_app_id;
}
