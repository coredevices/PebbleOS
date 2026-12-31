/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <string.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/protocol.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>

#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/blob_db/app_glance_db.h>
#include <pebble/services/blob_db/chat_db.h>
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
#include <pebble/services/timeline/item.h>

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
  //! For peers without 64-bit times
  BlobDBNarrowTime32Impl narrow_time32;
  const char *name;
  //! Values are timeline items, whose header has a 32-bit timestamp for peers without 64-bit times
  bool timeline_items;
  bool disabled;
} BlobDB;

static int prv_narrow_timeline_item(uint8_t *val, int val_len) {
  if (val_len < (int)sizeof(SerializedTimelineItemHeader)) {
    return val_len;
  }
  return timeline_item_serialized_narrow(val, val_len);
}

#ifdef CONFIG_SERVICE_SEND_TEXT_SERVICE
// Adapt the three settings stores to BlobDB's per-database callbacks.
#define CHAT_STORE(name, db)                                                   \
  static int name##_insert(const uint8_t *k, int n, const uint8_t *v, int l) { \
    return chat_db_insert(db, k, n, v, l);                                     \
  }                                                                            \
  static int name##_read(const uint8_t *k, int n, uint8_t *v, int l) {         \
    return chat_db_read(db, k, n, v, l);                                       \
  }                                                                            \
  static int name##_length(const uint8_t *k, int n) {                          \
    return chat_db_length(db, k, n);                                           \
  }                                                                            \
  static int name##_delete(const uint8_t *k, int n) {                          \
    return chat_db_delete(db, k, n);                                           \
  }                                                                            \
  static int name##_flush(void) {                                              \
    return chat_db_flush(db);                                                  \
  }                                                                            \
  static int name##_compact(void) {                                            \
    return chat_db_compact(db);                                                \
  }

CHAT_STORE(chats, BlobDBIdChats)
CHAT_STORE(messages, BlobDBIdChatMessages)
CHAT_STORE(networks, BlobDBIdNetworks)
#define CHAT_DB(prefix)         \
  {.insert = prefix##_insert,   \
   .get_len = prefix##_length,  \
   .read = prefix##_read,       \
   .del = prefix##_delete,      \
   .flush = prefix##_flush,     \
   .compact = prefix##_compact, \
   .name = #prefix}
#else
#define CHAT_DB(prefix) {.disabled = true}
#endif

static const BlobDB s_blob_dbs[NumBlobDBs] = {
  [BlobDBIdChats] = CHAT_DB(chats),
  [BlobDBIdChatMessages] = CHAT_DB(messages),
  [BlobDBIdNetworks] = CHAT_DB(networks),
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
        .narrow_time32 = prv_narrow_timeline_item,
        .name = "pin_db",
        .timeline_items = true,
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
        .narrow_time32 = prv_narrow_timeline_item,
        .name = "reminder_db",
        .timeline_items = true,
      },
  [BlobDBIdNotifs] =
      {
        .init = notif_db_init,
        .insert = notif_db_insert,
        .get_len = notif_db_get_len,
        .read = notif_db_read,
        .del = notif_db_delete,
        .flush = notif_db_flush,
        .narrow_time32 = prv_narrow_timeline_item,
        .name = "notif_db",
        .timeline_items = true,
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
        .narrow_time32 = ios_notif_pref_db_narrow_time32,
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

PBL_WIRE_CHANNEL_DEFINE(blob_db_chan);

// Last changes, indexed by sequence number, for subscribers to copy
#define NUM_CHANGES 12

static struct {
  uint32_t seq;
  struct blob_db_change change;
} s_changes[NUM_CHANGES];
static uint32_t s_change_seq;

// Per task, the change it was last told to be lost and the newest change made by then, which
// reading the databases again covered
static struct {
  uint32_t lost_seq;
  uint32_t resynced_seq;
} s_lost[NumPebbleTask];

bool blob_db_get_change(void *data, struct blob_db_change *change) {
  const uint32_t seq = (uintptr_t)data;
  const PebbleTask task = pebble_task_get_current();
  bool found;
  bool lost = false;
  bool newly_lost = false;
  pbl_irq_lock();
  found = (s_changes[seq % NUM_CHANGES].seq == seq);
  if (found) {
    *change = s_changes[seq % NUM_CHANGES].change;
  } else if (task >= NumPebbleTask) {
    lost = true;
  } else if (seq == s_lost[task].lost_seq) {
    // Another subscriber of the task
    lost = true;
  } else if ((s_change_seq - seq) < (s_change_seq - s_lost[task].resynced_seq)) {
    s_lost[task].lost_seq = seq;
    s_lost[task].resynced_seq = s_change_seq;
    lost = true;
    newly_lost = true;
  }
  pbl_irq_unlock();
  if (found) {
    change->event.key = (change->event.key_len > 0) ? change->key : nullptr;
    return true;
  }
  if (newly_lost) {
    PBL_LOG_WRN("BlobDB change %" PRIu32 " no longer kept", seq);
  }
  if (lost) {
    *change = (struct blob_db_change){.lost = true};
  }
  return lost;
}

void blob_db_event_put(BlobDBEventType type, BlobDBId db_id, const uint8_t *key, int key_len) {
  struct blob_db_change change = {
    .event = {
      .db_id = db_id,
      .type = type,
      .key_len = (uint8_t)PBL_MIN(PBL_MAX(key_len, 0), BLOB_DB_CHANGE_KEY_MAX),
    },
  };
  if (change.event.key_len > 0) {
    memcpy(change.key, key, change.event.key_len);
  }

  pbl_irq_lock();
  // Sequence numbers start at 1, as 0 is the initial value of unused slots
  const uint32_t seq = ++s_change_seq;
  s_changes[seq % NUM_CHANGES].seq = seq;
  s_changes[seq % NUM_CHANGES].change = change;
  pbl_irq_unlock();

  pbl_wire_publish(&blob_db_chan, (void *)(uintptr_t)seq);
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

// A whole header, as the databases read it before checking the length, and a time a phone can
// send, which also keeps the end time of an item from overflowing
static bool prv_timeline_item_valid(const uint8_t *val, int val_len) {
  if (val_len < (int)sizeof(SerializedTimelineItemHeader)) {
    return false;
  }
  const int64_t timestamp =
      (int64_t)pbl_get_le64(val + offsetof(SerializedTimelineItemHeader, common.timestamp));
  return PBL_PP_TIME64_VALID(timestamp);
}

int blob_db_insert(BlobDBId db_id, const uint8_t *key, int key_len, const uint8_t *val,
                   int val_len) {
  if (!prv_db_valid(db_id)) {
    return -ENODEV;
  }

  const BlobDB *db = &s_blob_dbs[db_id];
  if (db->timeline_items && !prv_timeline_item_valid(val, val_len)) {
    PBL_LOG_WRN("Rejecting a short timeline item or one with an out of range time");
    return -EINVAL;
  }
  if (db->insert) {
    int rv = db->insert(key, key_len, val, val_len);
    if (rv == 0) {
      blob_db_event_put(BlobDBEventTypeInsert, db_id, key, key_len);
    }

    return rv;
  }

  return -ENOTSUP;
}

int blob_db_insert_time32(BlobDBId db_id, const uint8_t *key, int key_len, const uint8_t *val,
                          int val_len) {
  if (!prv_db_valid(db_id) || !s_blob_dbs[db_id].timeline_items) {
    return blob_db_insert(db_id, key, key_len, val, val_len);
  }
  if (val_len < (int)TIMELINE_ITEM_HEADER_TIME32_SIZE) {
    return -EINVAL;
  }
  size_t wide_len;
  uint8_t *wide = timeline_item_serialized_widen(val, val_len, &wide_len);
  if (!wide) {
    return -ENOMEM;
  }
  const int rv = blob_db_insert(db_id, key, key_len, wide, wide_len);
  pbl_free(wide);
  return rv;
}

int blob_db_narrow_time32(BlobDBId db_id, uint8_t *val, int val_len) {
  if (!prv_db_valid(db_id) || !s_blob_dbs[db_id].narrow_time32) {
    return val_len;
  }
  return s_blob_dbs[db_id].narrow_time32(val, val_len);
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
