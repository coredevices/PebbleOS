/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "api_types.h"

#include <stdint.h>
#include <time.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/util/list.h>
#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_blob_db BlobDB
 * @ingroup services
 * @brief Key/value databases the phone synchronizes with the watch.
 *
 * BlobDB is a single API in front of several key/value stores (pins, apps, reminders,
 * notifications, weather, settings, ...), each identified by a ::BlobDBId. The phone writes
 * to them over the Pebble Protocol BlobDB endpoints; the wire format, command opcodes and
 * response codes are described in @c docs/reference/blob-db.md.
 *
 * Each database implements the @c BlobDB*Impl callbacks and is registered with its id in
 * the @c s_blob_dbs table of @c pebble/apps/common/services/blob_db/api.c. Callbacks are blocking
 * and return once the command has been executed; a database is not guaranteed to persist across
 * reboots. Unimplemented operations return @c -ENOTSUP.
 *
 * Databases that track dirty records (records written on the watch and not yet acknowledged
 * by the phone) can be written back to the phone with the sync API (see
 * @ref services_blob_db_sync).
 *
 * @code{.c}
 * const Uuid key = ...;
 * int rv = blob_db_insert(BlobDBIdContacts, (const uint8_t *)&key, sizeof(key), val, val_len);
 *
 * int len = blob_db_get_len(BlobDBIdContacts, (const uint8_t *)&key, sizeof(key));
 * if (len > 0) {
 *   uint8_t *buf = pbl_malloc_check(len);
 *   rv = blob_db_read(BlobDBIdContacts, (const uint8_t *)&key, sizeof(key), buf, len);
 *   ...
 *   pbl_free(buf);
 * }
 * @endcode
 * @{
 */

/** @brief Database identifiers, as sent on the wire. */
typedef enum PBL_PACKED {
  /** Test database, not registered. */
  BlobDBIdTest = 0x00,
  /** Timeline pins (see @ref services_blob_db_pin_db). */
  BlobDBIdPins = 0x01,
  /** Installed apps (see @ref services_blob_db_app_db). */
  BlobDBIdApps = 0x02,
  /** Reminders (see @ref services_blob_db_reminder_db). */
  BlobDBIdReminders = 0x03,
  /** Notifications (see @ref services_blob_db_notif_db). */
  BlobDBIdNotifs = 0x04,
  /** Weather locations (see @ref services_blob_db_weather_db). */
  BlobDBIdWeather = 0x05,
  /** iOS notification preferences (see @ref services_blob_db_ios_notif_pref_db). */
  BlobDBIdiOSNotifPref = 0x06,
  /** System preferences (see @ref services_blob_db_prefs_db). */
  BlobDBIdPrefs = 0x07,
  /** Contacts (see @ref services_blob_db_contacts_db). */
  BlobDBIdContacts = 0x08,
  /** Watch app preferences (see @ref services_blob_db_watch_app_prefs_db). */
  BlobDBIdWatchAppPrefs = 0x09,
  /** Health typicals and averages (see @ref services_blob_db_health_db). */
  BlobDBIdHealth = 0x0A,
  /** App glances (see @ref services_blob_db_app_glance_db). */
  BlobDBIdAppGlance = 0x0B,
  /** Synced settings (see @ref services_blob_db_settings_blob_db). */
  BlobDBIdSettings = 0x0C,
  BlobDBIdChats = 0x0D,
  BlobDBIdChatMessages = 0x0E,
  BlobDBIdNetworks = 0x0F,
  /** Number of database ids. */
  NumBlobDBs,
} BlobDBId;

/** @brief Change of a database. */
typedef struct {
  /** Database. */
  BlobDBId db_id;
  /** Kind of change. */
  BlobDBEventType type;
  /** Key of the record, NULL for a flush. */
  uint8_t *key;
  /** Length of @ref key in bytes. */
  uint8_t key_len;
} PebbleBlobDBEvent;

/** @brief Longest key kept for a change; longer keys are truncated. */
#define BLOB_DB_CHANGE_KEY_MAX 48

/** @brief Copy of a change of a database. */
struct blob_db_change {
  /**
   * Changes are no longer kept: any record of any database may have changed, and @ref event is not
   * set.
   */
  bool lost;
  /** Change, its key pointing to @ref key. */
  PebbleBlobDBEvent event;
  /** Key, truncated to @ref BLOB_DB_CHANGE_KEY_MAX bytes. */
  uint8_t key[BLOB_DB_CHANGE_KEY_MAX];
};

/**
 * @brief Notified when a database changes.
 *
 * The data identifies the change; read it with blob_db_get_change() from the subscriber.
 */
PBL_WIRE_CHANNEL_DECLARE(blob_db_chan);

/**
 * @brief Get a change notified to @ref blob_db_chan.
 *
 * The last changes are kept, so a subscriber running late may find its change gone. It is then
 * told once that changes were lost, see @ref blob_db_change.lost, to read again what it keeps of
 * the databases, and gets nothing for the other changes that were made before that.
 *
 * @param data Data of the notification.
 * @param[out] change Copy of the change.
 * @return true if @p change was set, false if there is nothing to handle.
 */
bool blob_db_get_change(void *data, struct blob_db_change *change);
static_assert(sizeof(BlobDBId) == 1, "BlobDBId is larger than 1 byte");

/**
 * @brief Node of a list of records that have not been synced to the phone yet.
 *
 * Allocated with the key appended; free a whole list with blob_db_util_free_dirty_list().
 */
typedef struct {
  /** List node. */
  ListNode node;
  /** Time the record was last modified. */
  time_t last_updated;
  /** Length of @ref key in bytes. */
  int key_len;
  /** Key data. */
  uint8_t key[];
} BlobDBDirtyItem;

/**
 * @brief Initialize a database.
 *
 * Called once at boot by blob_db_init_dbs().
 */
typedef void (*BlobDBInitImpl)(void);

/**
 * @brief Insert or replace a record.
 *
 * Blocking.
 *
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param val Value data.
 * @param val_len Length of @p val in bytes.
 * @return 0 on success, a negative errno otherwise.
 */
typedef int (*BlobDBInsertImpl)(const uint8_t *key, int key_len, const uint8_t *val, int val_len);

/**
 * @brief Insert a record from a peer without 64-bit times.
 *
 * As blob_db_insert(), for a value in the layout of such peers: timeline items (Pins, Reminders,
 * Notifs) have a 32-bit timestamp in their header, and are widened to the current layout.
 *
 * @param db_id Database.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param val Value data.
 * @param val_len Length of @p val in bytes.
 * @retval -EINVAL A timeline item shorter than its header.
 * @retval -ENOMEM Not enough memory to widen it.
 * @return Same as blob_db_insert() otherwise.
 */
int blob_db_insert_time32(BlobDBId db_id, const uint8_t *key, int key_len, const uint8_t *val,
                          int val_len);

/**
 * @brief Rewrite a value read with blob_db_read() in place for a peer without 64-bit times.
 *
 * The inverse of blob_db_insert_time32(); times that do not fit in 32 unsigned bits are clamped.
 *
 * @param db_id Database.
 * @param[in,out] val Value.
 * @param val_len Length of @p val in bytes.
 * @return The new length.
 */
int blob_db_narrow_time32(BlobDBId db_id, uint8_t *val, int val_len);

/**
 * @brief Get the length of a record's value.
 *
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @return Length of the value in bytes, 0 if the key does not exist, or a negative errno.
 */
typedef int (*BlobDBGetLenImpl)(const uint8_t *key, int key_len);

/**
 * @brief Read a record's value.
 *
 * Blocking.
 *
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param[out] val_out Buffer of @p val_len bytes.
 * @param val_len Number of bytes to copy.
 * @return 0 on success, a negative errno otherwise.
 */
typedef int (*BlobDBReadImpl)(const uint8_t *key, int key_len, uint8_t *val_out, int val_len);

/**
 * @brief Delete a record.
 *
 * Blocking.
 *
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @return 0 on success, a negative errno otherwise.
 */
typedef int (*BlobDBDeleteImpl)(const uint8_t *key, int key_len);

/**
 * @brief Delete all records.
 *
 * Blocking.
 *
 * @return 0 on success, a negative errno otherwise.
 */
typedef int (*BlobDBFlushImpl)(void);

/**
 * @brief Check whether the database holds records not yet synced to the phone.
 *
 * @param[out] is_dirty_out Set to true if there is at least one dirty record. Undefined on
 * failure.
 * @return 0 if the query succeeded, a negative errno otherwise.
 */
typedef int (*BlobDBIsDirtyImpl)(bool *is_dirty_out);

/**
 * @brief Build the list of records not yet synced to the phone.
 *
 * The list size is unbounded; it may be incomplete when memory runs out.
 *
 * @return Heap-allocated list with one node per dirty record, NULL if there is none.
 */
typedef BlobDBDirtyItem *(*BlobDBGetDirtyListImpl)(void);

/**
 * @brief Mark a record as synced.
 *
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @return 0 on success, a negative errno otherwise.
 */
typedef int (*BlobDBMarkSyncedImpl)(const uint8_t *key, int key_len);

/**
 * @brief Reclaim unused space in the backing settings file.
 *
 * Blocking. Only databases backed by a settings file implement it.
 *
 * @return 0 on success, a negative errno otherwise.
 */
typedef int (*BlobDBCompactImpl)(void);

/**
 * @brief Rewrite a value read from the database in place for phones without 64-bit times.
 *
 * @param[in,out] val Value.
 * @param val_len Length of @p val in bytes.
 * @return The new length.
 */
typedef int (*BlobDBNarrowTime32Impl)(uint8_t *val, int val_len);

/**
 * @brief Notify @ref blob_db_chan of a change.
 *
 * The change is kept, with its key truncated to @ref BLOB_DB_CHANGE_KEY_MAX bytes, until newer
 * changes replace it.
 *
 * @param type Event type.
 * @param db_id Database the event refers to.
 * @param key Key data, may be NULL when @p key_len is 0.
 * @param key_len Length of @p key in bytes.
 */
void blob_db_event_put(BlobDBEventType type, BlobDBId db_id, const uint8_t *key, int key_len);

/** @brief Call the init callback of every database. */
void blob_db_init_dbs(void);

/**
 * @brief Compact every database that implements ::BlobDBCompactImpl.
 *
 * Must be called after blob_db_init_dbs(). Performs flash I/O: call it from a background work queue
 * callback, not from the main event loop.
 */
void blob_db_compact_growable_dbs(void);

/**
 * @brief List the databases that hold records not yet synced to the phone.
 *
 * @param[out] ids Array of at least ::NumBlobDBs entries, filled with dirty ::BlobDBId values.
 * @param[out] num_ids Number of entries written to @p ids.
 */
void blob_db_get_dirty_dbs(uint8_t *ids, uint8_t *num_ids);

/**
 * @brief Insert or replace a record in a database.
 *
 * Emits a ::BlobDBEventTypeInsert event on success.
 *
 * @param db_id Database.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param val Value data.
 * @param val_len Length of @p val in bytes.
 * @retval 0 Inserted.
 * @retval -ENODEV Invalid or disabled database.
 * @retval -ENOTSUP Operation not supported by the database.
 * @retval -EINVAL A timeline item whose time is out of the range of protocol times, see
 * @ref PBL_PP_TIME64_VALID.
 * @return Other negative errno values from ::BlobDBInsertImpl.
 */
int blob_db_insert(BlobDBId db_id, const uint8_t *key, int key_len, const uint8_t *val,
                   int val_len);

/**
 * @brief Get the length of a record's value.
 *
 * @param db_id Database.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @return Length in bytes, 0 if the key does not exist, or a negative errno (@c -ENODEV for an
 * invalid database, @c -ENOTSUP if unsupported).
 */
int blob_db_get_len(BlobDBId db_id, const uint8_t *key, int key_len);

/**
 * @brief Read a record's value.
 *
 * @param db_id Database.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @param[out] val_out Buffer of @p val_len bytes.
 * @param val_len Number of bytes to copy, usually from blob_db_get_len().
 * @retval 0 Read.
 * @retval -ENODEV Invalid or disabled database.
 * @retval -ENOTSUP Operation not supported by the database.
 * @return Other negative errno values from ::BlobDBReadImpl.
 */
int blob_db_read(BlobDBId db_id, const uint8_t *key, int key_len, uint8_t *val_out, int val_len);

/**
 * @brief Delete a record.
 *
 * Emits a ::BlobDBEventTypeDelete event on success.
 *
 * @param db_id Database.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @retval 0 Deleted.
 * @retval -ENODEV Invalid or disabled database.
 * @retval -ENOTSUP Operation not supported by the database.
 * @return Other negative errno values from ::BlobDBDeleteImpl.
 */
int blob_db_delete(BlobDBId db_id, const uint8_t *key, int key_len);

/**
 * @brief Delete all records of a database.
 *
 * Emits a ::BlobDBEventTypeFlush event on success.
 *
 * @param db_id Database.
 * @retval 0 Flushed.
 * @retval -ENODEV Invalid or disabled database.
 * @retval -ENOTSUP Operation not supported by the database.
 * @return Other negative errno values from ::BlobDBFlushImpl.
 */
int blob_db_flush(BlobDBId db_id);

/**
 * @brief Get the records of a database that have not been synced to the phone.
 *
 * Records written by the phone are always marked as synced. Use the API in
 * @ref services_blob_db_sync to start a sync.
 *
 * @param db_id Database.
 * @return Heap-allocated list (free with blob_db_util_free_dirty_list()), or NULL if there are
 * no dirty records or the database does not track them.
 */
BlobDBDirtyItem *blob_db_get_dirty_list(BlobDBId db_id);

/**
 * @brief Mark a record as synced.
 *
 * Used when the phone acknowledges a write during a sync.
 *
 * @param db_id Database.
 * @param key Key data.
 * @param key_len Length of @p key in bytes.
 * @retval 0 Marked.
 * @retval -ENODEV Invalid or disabled database.
 * @retval -ENOTSUP Operation not supported by the database.
 * @return Other negative errno values from ::BlobDBMarkSyncedImpl.
 */
int blob_db_mark_synced(BlobDBId db_id, uint8_t *key, int key_len);

/** @} */
