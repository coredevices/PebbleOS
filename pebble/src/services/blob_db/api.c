/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stddef.h>

#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pebble/services/blob_db/chat_db.h>

#include <pebble/core/events.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/blob_db/app_glance_db.h>
#include <pebble/services/blob_db/contacts_db.h>
#include <pebble/services/blob_db/health_db.h>
#include <pebble/services/blob_db/ios_notif_pref_db.h>
#include <pebble/services/blob_db/notif_db.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/prefs_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/blob_db/settings_blob_db.h>
#include <pebble/services/blob_db/watch_app_prefs_db.h>
#ifdef CONFIG_SERVICE_WEATHER
#include <pebble/services/blob_db/weather_db.h>
#endif

PBL_LOG_MODULE_DEFINE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

typedef struct {
  BlobDBInitImpl init;
  BlobDBInsertImpl insert;
  BlobDBGetLenImpl get_len;
  BlobDBReadImpl read;
  BlobDBDeleteImpl del;
  BlobDBFlushImpl flush;
  BlobDBIsDirtyImpl is_dirty;
  BlobDBGetDirtyListImpl get_dirty_list;
  BlobDBMarkSyncedImpl mark_synced;
  BlobDBCompactImpl compact;
  const char *name;
  bool disabled;
} BlobDB;

static const BlobDB s_blob_dbs[NumBlobDBs] = {
  [BlobDBIdPins] =
      {
        .init = pin_db_init,
        .insert = pin_db_insert,
        .get_len = pin_db_get_len,
        .read = pin_db_read,
        .del = pin_db_delete,
        .flush = pin_db_flush,
        .is_dirty = pin_db_is_dirty,
        .get_dirty_list = pin_db_get_dirty_list,
        .mark_synced = pin_db_mark_synced,
        .compact = pin_db_compact,
        .name = "pin_db",
      },
  [BlobDBIdApps] =
      {
        .init = app_db_init,
        .insert = app_db_insert,
        .get_len = app_db_get_len,
        .read = app_db_read,
        .del = app_db_delete,
        .flush = app_db_flush,
        .compact = app_db_compact,
        .name = "app_db",
      },
  [BlobDBIdReminders] =
      {
        .init = reminder_db_init,
        .insert = reminder_db_insert,
        .get_len = reminder_db_get_len,
        .read = reminder_db_read,
        .del = reminder_db_delete,
        .flush = reminder_db_flush,
        .is_dirty = reminder_db_is_dirty,
        .get_dirty_list = reminder_db_get_dirty_list,
        .mark_synced = reminder_db_mark_synced,
        .compact = reminder_db_compact,
        .name = "reminder_db",
      },
  [BlobDBIdNotifs] =
      {
        .init = notif_db_init,
        .insert = notif_db_insert,
        .get_len = notif_db_get_len,
        .read = notif_db_read,
        .del = notif_db_delete,
        .flush = notif_db_flush,
        .name = "notif_db",
      },
  [BlobDBIdChat] =
      {
        .init = chat_db_init,
        .insert = chat_db_insert,
        .get_len = chat_db_get_len,
        .read = chat_db_read,
        .del = chat_db_delete,
        .flush = chat_db_flush,
        .compact = chat_db_compact,
        .name = "chat_db",
      },
#ifdef CONFIG_SERVICE_WEATHER
  [BlobDBIdWeather] =
      {
        .init = weather_db_init,
        .insert = weather_db_insert,
        .get_len = weather_db_get_len,
        .read = weather_db_read,
        .del = weather_db_delete,
        .flush = weather_db_flush,
        .compact = weather_db_compact,
        .name = "weather_db",
      },
#else
  [BlobDBIdWeather] =
      {
        .disabled = true,
      },
#endif
  [BlobDBIdiOSNotifPref] =
      {
        .init = ios_notif_pref_db_init,
        .insert = ios_notif_pref_db_insert,
        .get_len = ios_notif_pref_db_get_len,
        .read = ios_notif_pref_db_read,
        .del = ios_notif_pref_db_delete,
        .flush = ios_notif_pref_db_flush,
        .is_dirty = ios_notif_pref_db_is_dirty,
        .get_dirty_list = ios_notif_pref_db_get_dirty_list,
        .mark_synced = ios_notif_pref_db_mark_synced,
        .compact = ios_notif_pref_db_compact,
        .name = "ios_notif_pref_db",
      },
  [BlobDBIdPrefs] =
      {
        .init = prefs_db_init,
        .insert = prefs_db_insert,
        .get_len = prefs_db_get_len,
        .read = prefs_db_read,
        .del = prefs_db_delete,
        .flush = prefs_db_flush,
        .name = "prefs_db",
      },
  [BlobDBIdContacts] =
      {
        .init = contacts_db_init,
        .insert = contacts_db_insert,
        .get_len = contacts_db_get_len,
        .read = contacts_db_read,
        .del = contacts_db_delete,
        .flush = contacts_db_flush,
        .compact = contacts_db_compact,
        .name = "contacts_db",
      },
  [BlobDBIdWatchAppPrefs] =
      {
        .init = watch_app_prefs_db_init,
        .insert = watch_app_prefs_db_insert,
        .get_len = watch_app_prefs_db_get_len,
        .read = watch_app_prefs_db_read,
        .del = watch_app_prefs_db_delete,
        .flush = watch_app_prefs_db_flush,
        .compact = watch_app_prefs_db_compact,
        .name = "watch_app_prefs_db",
      },
  [BlobDBIdHealth] =
      {
        .init = health_db_init,
        .insert = health_db_insert,
        .get_len = health_db_get_len,
        .read = health_db_read,
        .del = health_db_delete,
        .flush = health_db_flush,
        .compact = health_db_compact,
        .name = "health_db",
      },
  [BlobDBIdAppGlance] =
      {
        .init = app_glance_db_init,
        .insert = app_glance_db_insert,
        .get_len = app_glance_db_get_len,
        .read = app_glance_db_read,
        .del = app_glance_db_delete,
        .flush = app_glance_db_flush,
        .compact = app_glance_db_compact,
        .name = "app_glance_db",
      },
  [BlobDBIdSettings] = {
    .init = settings_blob_db_init,
    .insert = settings_blob_db_insert,
    .get_len = settings_blob_db_get_len,
    .read = settings_blob_db_read,
    .del = settings_blob_db_delete,
    .flush = settings_blob_db_flush,
    .is_dirty = settings_blob_db_is_dirty,
    .get_dirty_list = settings_blob_db_get_dirty_list,
    .mark_synced = settings_blob_db_mark_synced,
    .name = "settings_blob_db",
  },
};

static bool prv_db_valid(BlobDBId db_id) {
  return (db_id < NumBlobDBs) && (!s_blob_dbs[db_id].disabled);
}

void blob_db_event_put(BlobDBEventType type, BlobDBId db_id, const uint8_t *key, int key_len) {
  // copy key for event
  uint8_t *key_bytes = nullptr;
  if (key_len > 0) {
    key_bytes = pbl_malloc(key_len);
    memcpy(key_bytes, key, key_len);
  }

  PebbleEvent e = {
    .type = PEBBLE_BLOBDB_EVENT,
    .blob_db = {
      .db_id = db_id,
      .type = type,
      .key = key_bytes,
      .key_len = (uint8_t)key_len,
    }
  };
  event_put(&e);
}

void blob_db_init_dbs(void) {
  const BlobDB *db = s_blob_dbs;
  for (int i = 0; i < NumBlobDBs; ++i, ++db) {
    if (db->init) {
      db->init();
    }
  }
}

void blob_db_compact_growable_dbs(void) {
  PBL_LOG_INFO("blob_db_compact_growable_dbs: start");
  const BlobDB *db = s_blob_dbs;
  for (int i = 0; i < NumBlobDBs; ++i, ++db) {
    if (!db->compact) {
      continue;
    }
    const int rv = db->compact();
    PBL_LOG_INFO("blob_db_compact_growable_dbs: %s -> %d", db->name ? db->name : "?", rv);
  }
  PBL_LOG_INFO("blob_db_compact_growable_dbs: done");
}

void blob_db_get_dirty_dbs(uint8_t *ids, uint8_t *num_ids) {
  const BlobDB *db = s_blob_dbs;
  *num_ids = 0;
  for (uint8_t i = 0; i < NumBlobDBs; ++i, ++db) {
    bool is_dirty = false;
    if (db->is_dirty && (db->is_dirty(&is_dirty) == 0) && is_dirty) {
      ids[*num_ids] = i;
      *num_ids += 1;
    }
  }
}

int blob_db_insert(BlobDBId db_id, const uint8_t *key, int key_len, const uint8_t *val,
                   int val_len) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->insert) {
    int rv = db->insert(key, key_len, val, val_len);
    if (rv == 0) {
      blob_db_event_put(BlobDBEventTypeInsert, db_id, key, key_len);
    }

    return rv;
  }

  return -ENOTSUP;
}

int blob_db_get_len(BlobDBId db_id, const uint8_t *key, int key_len) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->get_len) {
    return db->get_len(key, key_len);
  }

  return -ENOTSUP;
}

int blob_db_read(BlobDBId db_id, const uint8_t *key, int key_len, uint8_t *val_out, int val_len) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->read) {
    return db->read(key, key_len, val_out, val_len);
  }

  return -ENOTSUP;
}

int blob_db_delete(BlobDBId db_id, const uint8_t *key, int key_len) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->del) {
    int rv = db->del(key, key_len);
    if (rv == 0) {
      blob_db_event_put(BlobDBEventTypeDelete, db_id, key, key_len);
    }
    return rv;
  }

  return -ENOTSUP;
}

int blob_db_flush(BlobDBId db_id) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->flush) {
    int rv = db->flush();
    if (rv == 0) {
      PBL_LOG_INFO("Flushing BlobDB with Id %d", db_id);
      blob_db_event_put(BlobDBEventTypeFlush, db_id, nullptr, 0);
    }
    return rv;
  }

  return -ENOTSUP;
}

BlobDBDirtyItem *blob_db_get_dirty_list(BlobDBId db_id) {
  if (!prv_db_valid(db_id)) {
    return nullptr;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->get_dirty_list) {
    return db->get_dirty_list();
  }

  return nullptr;
}

int blob_db_mark_synced(BlobDBId db_id, uint8_t *key, int key_len) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->mark_synced) {
    int rv = db->mark_synced(key, key_len);
    // TODO event?
    return rv;
  }

  return -ENOTSUP;
}
