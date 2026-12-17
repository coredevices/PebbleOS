/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/task_wdt/task_wdt.h>
#include <pbl/util/math.h>
#include <pbl/util/units.h>

#include <pebble/services/blob_db/timeline_item_storage.h>
#include <pebble/services/time.h>

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

#define MAX_CHILDREN_PER_PIN 3

// FIRM-1649: temporary instrumentation to catch long mutex hold/wait on the
// timeline item storage mutex. Suspected root cause of multi-second Main
// stalls during QuickView/alarm-save flows is settings_file compaction running
// under this mutex on SysWorkq.
#define FIRM_1649_MUTEX_WARN_MS 100

static uint64_t prv_storage_lock(TimelineItemStorage *storage, const char *op) {
  uint64_t before = pbl_uptime_ticks();
  pbl_mutex_lock(&storage->mutex, PBL_FOREVER);
  uint64_t after = pbl_uptime_ticks();
  uint32_t wait_ms = (uint32_t)(((after - before) * 1000) / PBL_TICK_HZ);
  if (wait_ms >= FIRM_1649_MUTEX_WARN_MS) {
    PBL_LOG_WRN("FIRM-1649: %s waited %" PRIu32 "ms for %s mutex", op, wait_ms, storage->name);
  }
  return after;
}

static void prv_storage_unlock(TimelineItemStorage *storage, uint64_t lock_ticks, const char *op) {
  uint32_t hold_ms = (uint32_t)(((pbl_uptime_ticks() - lock_ticks) * 1000) / PBL_TICK_HZ);
  pbl_mutex_unlock(&storage->mutex);
  if (hold_ms >= FIRM_1649_MUTEX_WARN_MS) {
    PBL_LOG_WRN("FIRM-1649: %s held %s mutex for %" PRIu32 "ms", op, storage->name, hold_ms);
  }
}

typedef struct {
  Uuid parent_id;
  Uuid children_ids[MAX_CHILDREN_PER_PIN];
  int num_children;
  bool find_all;
} FindChildrenInfo;

typedef struct {
  time_t current;
  time_t best;
  Uuid id;
  uint32_t max_age;
  TimelineItemStorageFilterCallback filter_cb;
  bool found;
} NextInfo;

typedef struct {
  time_t earliest;
} GcInfo;

typedef struct {
  bool empty;
} AnyInfo;

static int prv_legacy_delete_with_parent(TimelineItemStorage *storage, const Uuid *parent_id);

// callback for pbl_settings_each that finds the first item by timestamp
static bool prv_each_first_item(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                void *context) {
  if (info->val_len < sizeof(SerializedTimelineItemHeader) ||
      info->key_len != UUID_SIZE) { // deleted or malformed values
    if (info->key_len != UUID_SIZE) {
      PBL_LOG_WRN("Found reminder with invalid key size %u; ignoring.", (unsigned)info->key_len);
    }
    return true;
  }

  SerializedTimelineItemHeader hdr;
  pbl_settings_read_val(file, &hdr, sizeof(SerializedTimelineItemHeader));
  // Restore flags & status
  hdr.common.flags = ~hdr.common.flags;
  hdr.common.status = ~hdr.common.status;

  NextInfo *next_info = (NextInfo *)context;
  time_t timestamp = timeline_item_get_tz_timestamp(&hdr.common);

  // check if filter callback exists, then check if we should keep the item.
  bool filtered_out = false;
  if (next_info->filter_cb && !next_info->filter_cb(&hdr, context)) {
    filtered_out = true;
  }

  if (!filtered_out && (timestamp < next_info->best || !next_info->found) &&
      (timestamp >= next_info->current - (time_t)next_info->max_age)) {
    next_info->found = true;
    next_info->best = timestamp;
    pbl_settings_read_key(file, (uint8_t *)&next_info->id, sizeof(Uuid));
  }

  return true; // continue iterating
}

static bool prv_each_any_item(struct pbl_settings_file *file, struct pbl_settings_record *info,
                              void *context) {
  if (info->val_len < sizeof(SerializedTimelineItemHeader) || info->key_len != UUID_SIZE) {
    return true; // continue looking
  }

  AnyInfo *anyinfo = context;
  anyinfo->empty = false;

  return false; // we found a valid entry
}

static bool prv_each_find_children(struct pbl_settings_file *file, struct pbl_settings_record *info,
                                   void *context) {
  FindChildrenInfo *find_info = (FindChildrenInfo *)context;
  if (info->val_len < sizeof(SerializedTimelineItemHeader) || info->key_len != UUID_SIZE) {
    // malformed values; deleted values have their lengths set to 0
    if (info->key_len != UUID_SIZE) {
      PBL_LOG_WRN("Found malformed item with invalid key/val sizes; ignoring.");
    }
    return true;
  }

  SerializedTimelineItemHeader hdr;
  pbl_settings_read_val(file, &hdr, sizeof(SerializedTimelineItemHeader));
  // Restore flags & status
  hdr.common.flags = ~hdr.common.flags;
  hdr.common.status = ~hdr.common.status;
  if (uuid_equal(&find_info->parent_id, &hdr.common.parent_id)) {
    find_info->children_ids[find_info->num_children++] = hdr.common.id;
  }

  // continue iterating if more children are expected and we want them all
  return ((find_info->num_children < MAX_CHILDREN_PER_PIN) && find_info->find_all);
}

///////////////////////////////////
// Public API
///////////////////////////////////

bool timeline_item_storage_is_empty(TimelineItemStorage *storage) {
  bool rv = true;

  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  AnyInfo any_info = {.empty = true};
  pbl_settings_each(&storage->file, prv_each_any_item, &any_info);
  rv = any_info.empty;

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_next_item(TimelineItemStorage *storage, Uuid *id_out,
                                    TimelineItemStorageFilterCallback filter_cb) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  NextInfo next_info = {};
  next_info.current = pbl_realtime();
  next_info.max_age = storage->max_item_age;
  next_info.filter_cb = filter_cb;

  int rv;
  pbl_settings_each(&storage->file, prv_each_first_item, &next_info);
  if (!next_info.found) {
    rv = -ENOENT;
    goto cleanup;
  }

  *id_out = next_info.id;
  rv = 0;

cleanup:
  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

bool timeline_item_storage_exists_with_parent(TimelineItemStorage *storage, const Uuid *parent_id) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  FindChildrenInfo info = {
    .parent_id = *parent_id,
    .num_children = 0,
    .find_all = false,
  };
  pbl_settings_each(&storage->file, prv_each_find_children, &info);

  prv_storage_unlock(storage, lock_ticks, __func__);
  return info.num_children > 0;
}

int timeline_item_storage_delete_with_parent(
    TimelineItemStorage *storage, const Uuid *parent_id,
    TimelineItemStorageChildDeleteCallback child_delete_cb) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  // Not migrated yet: a later attempt must not bring them back
  int rv = prv_legacy_delete_with_parent(storage, parent_id);
  if (rv < 0) {
    goto cleanup;
  }

  FindChildrenInfo info = {
    .parent_id = *parent_id,
    .num_children = 0,
    .find_all = true,
  };
  pbl_settings_each(&storage->file, prv_each_find_children, &info);

  for (int i = 0; i < info.num_children; ++i) {
    const void *key = &info.children_ids[i];
    rv = pbl_settings_delete(&storage->file, key, sizeof(Uuid));

    if (rv != 0) {
      goto cleanup;
    }

    if (child_delete_cb) {
      child_delete_cb((Uuid *)key);
    }
  }

cleanup:
  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

//! Caution: CommonTimelineItemHeader .flags & .status are stored inverted and not auto-restored
int timeline_item_storage_each(TimelineItemStorage *storage, TimelineItemStorageEachCallback each,
                               void *data) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);
  pbl_settings_each(&storage->file, each, data);
  prv_storage_unlock(storage, lock_ticks, __func__);
  return 0;
}

// Items in the 32-bit layout of earlier firmware are merged from its file into the current one.
//
// The legacy file is removed once all of its items are merged. Until then deletes and flushes
// apply to it too, so that a later attempt does not bring back what they removed, and of an item
// both files have the later modified copy is kept. A legacy file found next to the storage file
// was either left by a failed attempt, which a marker file records, or written by earlier
// firmware run again since the migration. The latter speaks for the synced items: those of the
// storage file are dropped before the merge.

#define MARKER_SUFFIX "-merging"

// A merge can take seconds of flash writes. Settings file rewrites end any suspension, so it is
// renewed after each of them.
static void prv_merge_wdt_suspend(void) {
  pbl_task_wdt_suspend(60 * 1000);
}

// The flags follow the timestamp, which is 4 bytes shorter in the 32-bit layout
#define TIME32_FLAGS_OFFSET (offsetof(SerializedTimelineItemHeader, common.flags) - 4)
#define TIME32_IDS_SIZE     offsetof(SerializedTimelineItemHeader, common.timestamp)

typedef struct {
  struct pbl_settings_file *file;
  //! The storage file may have the items already
  bool compare;
  int handled;
  int status;
} MigrateInfo;

static bool prv_is_time32_item(const struct pbl_settings_record *info) {
  return info->key_len == UUID_SIZE && info->val_len >= (int)TIMELINE_ITEM_HEADER_TIME32_SIZE;
}

static bool prv_count_item_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                              void *context) {
  if (prv_is_time32_item(info)) {
    (*(int *)context)++;
  }
  return true;
}

// Copies an item, keeping its sync state and modification time, unless the storage file has a
// copy modified as late.
static bool prv_migrate_item_cb(struct pbl_settings_file *old_file,
                                struct pbl_settings_record *info, void *context) {
  MigrateInfo *migrate = context;
  if (!prv_is_time32_item(info)) {
    return true; // skip deleted and malformed records
  }
  uint8_t key[UUID_SIZE];
  pbl_settings_read_key(old_file, key, sizeof(key));
  if (old_file->rewrite_error < 0) {
    migrate->status = old_file->rewrite_error;
    return false;
  }
  migrate->handled++;
  if (migrate->compare) {
    time_t modified;
    const int rv = pbl_settings_get_last_modified(migrate->file, key, sizeof(key), &modified);
    if (rv == 0 && modified >= info->last_modified) {
      return true;
    }
    if (rv < 0 && rv != -ENOENT) {
      migrate->status = rv;
      return false;
    }
  }
  if (info->val_len + (int)(sizeof(int64_t) - sizeof(uint32_t)) > PBL_SETTINGS_VAL_MAX_LEN) {
    PBL_LOG_WRN("Dropping a timeline item too long to widen");
    return true;
  }
  uint8_t *val = pbl_malloc(info->val_len);
  if (!val) {
    migrate->status = -ENOMEM;
    return false;
  }
  pbl_settings_read_val(old_file, val, info->val_len);
  size_t wide_len;
  uint8_t *wide = (old_file->rewrite_error < 0)
                      ? nullptr
                      : timeline_item_serialized_widen(val, info->val_len, &wide_len);
  pbl_free(val);
  if (!wide) {
    migrate->status = (old_file->rewrite_error < 0) ? old_file->rewrite_error : -ENOMEM;
    return false;
  }
  // Flags and status are stored inverted, which widening leaves alone
  int rv = pbl_settings_set_with_timestamp(migrate->file, key, sizeof(key), wide, wide_len,
                                           info->last_modified);
  pbl_free(wide);
  if ((rv == 0) && !info->dirty) {
    rv = pbl_settings_mark_synced(migrate->file, key, sizeof(key));
  }
  prv_merge_wdt_suspend();
  if (rv < 0) {
    migrate->status = rv;
    return false;
  }
  return true;
}

typedef struct {
  int synced;
  int max_dirty_len;
} DirtyScan;

static bool prv_scan_dirty_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                              void *context) {
  DirtyScan *scan = context;
  if (info->dirty) {
    scan->max_dirty_len = PBL_MAX(scan->max_dirty_len, (int)info->val_len);
  } else {
    scan->synced++;
  }
  return true;
}

static void prv_keep_dirty_cb(struct pbl_settings_file *old_file,
                              struct pbl_settings_file *new_file, struct pbl_settings_record *info,
                              void *context) {
  if (!info->dirty) {
    return;
  }
  uint8_t key[PBL_SETTINGS_KEY_MAX_LEN];
  pbl_settings_read_key(old_file, key, info->key_len);
  pbl_settings_read_val(old_file, context, info->val_len);
  pbl_settings_set_with_timestamp(new_file, key, info->key_len, context, info->val_len,
                                  info->last_modified);
}

// Keeps only the items not synced yet
static int prv_drop_synced(struct pbl_settings_file *file) {
  DirtyScan scan = {};
  int rv = pbl_settings_each(file, prv_scan_dirty_cb, &scan);
  if (rv < 0 || scan.synced == 0) {
    return rv;
  }
  uint8_t *buf = pbl_malloc(PBL_MAX(scan.max_dirty_len, 1));
  if (!buf) {
    return -ENOMEM;
  }
  rv = pbl_settings_rewrite(file, prv_keep_dirty_cb, buf);
  pbl_free(buf);
  return rv;
}

// Records that a merge is in progress, so that the storage file is not taken as one from before
// a downgrade at the next attempt
static int prv_create_marker(const char *marker) {
  struct pbl_fs_file file;
  int rv = pbl_fs_open(&file, marker, PBL_FS_O_RDWR | PBL_FS_O_CREATE);
  if (rv < 0) {
    return rv;
  }
  if (pbl_fs_size(&file) == 0) {
    rv = pbl_fs_truncate(&file, 1);
  }
  const int close_rv = pbl_fs_close(&file);
  return (rv < 0) ? rv : close_rv;
}

//! Opens the storage file and merges into it the items of the legacy file, which is then
//! removed.
//! @return 0 if the storage file is open, 1 if there is nothing to migrate, a negative errno
//! otherwise, the storage file being open if @p opened is set.
static int prv_migrate_time32(TimelineItemStorage *storage, const char *marker, bool *opened) {
  *opened = false;
  struct pbl_fs_dirent entry;
  int rv = pbl_fs_stat(storage->legacy_name, &entry);
  if (rv == -ENOENT) {
    // Left if a reset came between the removals
    pbl_fs_unlink(marker);
    return 1;
  }
  if (rv < 0) {
    return rv;
  }
  rv = pbl_fs_stat(storage->name, &entry);
  if (rv < 0 && rv != -ENOENT) {
    return rv;
  }
  const bool exists = (rv == 0);
  rv = pbl_fs_stat(marker, &entry);
  if (rv < 0 && rv != -ENOENT) {
    return rv;
  }
  const bool resuming = (rv == 0);
  PBL_LOG_INFO("Migrating %s to %s", storage->legacy_name, storage->name);
  if (!resuming) {
    // Before anything is written, so that a failure is resumed
    rv = prv_create_marker(marker);
    if (rv < 0) {
      PBL_LOG_ERR("Could not create %s, rv = %d", marker, rv);
      return rv;
    }
  }

  struct pbl_settings_file old_file;
  rv = pbl_settings_open_growable(&old_file, storage->legacy_name, storage->max_size, PBL_KIB(8));
  if (rv < 0) {
    return rv;
  }
  prv_merge_wdt_suspend();

  // Size the new file up front: every item grows by its timestamp, and its record header time
  // grows too once record times need 64 bits.
  int items = 0;
  pbl_settings_each(&old_file, prv_count_item_cb, &items);
  const int growth = (int)(sizeof(SerializedTimelineItemHeader) - TIMELINE_ITEM_HEADER_TIME32_SIZE +
                           sizeof(int64_t) - sizeof(uint32_t));
  const int needed = old_file.used_space + (items + 1) * growth;
  // An existing file grows as needed instead
  const int initial_size =
      exists ? PBL_KIB(8) : PBL_MIN(PBL_MAX(PBL_KIB(8), needed), (int)storage->max_size);
  rv = pbl_settings_open_growable(&storage->file, storage->name, storage->max_size, initial_size);
  if (rv < 0) {
    pbl_settings_close(&old_file);
    pbl_task_wdt_resume();
    return rv;
  }
  *opened = true;

  if (exists && !resuming) {
    // The legacy file is from earlier firmware run again
    rv = prv_drop_synced(&storage->file);
    if (storage->file.name == nullptr) {
      *opened = false;
    }
    prv_merge_wdt_suspend();
  }
  MigrateInfo info = {.file = &storage->file, .compare = exists};
  if (rv == 0 && *opened) {
    rv = pbl_settings_each(&old_file, prv_migrate_item_cb, &info);
    if (rv == 0) {
      rv = (info.status < 0) ? info.status : old_file.rewrite_error;
    }
    if (rv == 0 && info.handled != items) {
      rv = -EIO;
    }
  }
  pbl_settings_close(&old_file);
  pbl_task_wdt_resume();
  if (rv == 0) {
    rv = pbl_fs_unlink(storage->legacy_name);
  }
  if (rv < 0) {
    return rv;
  }
  pbl_fs_unlink(marker);
  return 0;
}

void timeline_item_storage_init(TimelineItemStorage *storage, char *filename,
                                const char *legacy_filename, uint32_t max_size, uint32_t max_age) {
  *storage = (TimelineItemStorage){
    .name = filename,
    .legacy_name = legacy_filename,
    .max_size = max_size,
    .max_item_age = max_age,
  };
  pbl_mutex_init(&storage->mutex);

  char marker[strlen(filename) + sizeof(MARKER_SUFFIX)];
  snprintf(marker, sizeof(marker), "%s" MARKER_SUFFIX, filename);
  bool opened;
  int rv = prv_migrate_time32(storage, marker, &opened);
  if (rv < 0) {
    PBL_LOG_ERR("Could not migrate %s, rv = %d; retrying at next boot", legacy_filename, rv);
    storage->legacy_pending = true;
  }
  if (opened) {
    return;
  }

  rv = pbl_settings_open_growable(&storage->file, storage->name, storage->max_size, PBL_KIB(8));
  if (rv < 0) {
    PBL_LOG_ERR("Unable to create settings file %s, rv = %d!", filename, rv);
  }
}

// Opens the legacy file while it exists.
// @return 1 if opened, 0 if there is none, or a negative errno.
static int prv_legacy_open(TimelineItemStorage *storage, struct pbl_settings_file *file) {
  if (!storage->legacy_pending) {
    return 0;
  }
  struct pbl_fs_dirent entry;
  int rv = pbl_fs_stat(storage->legacy_name, &entry);
  if (rv == -ENOENT) {
    storage->legacy_pending = false;
    return 0;
  }
  if (rv < 0) {
    return rv;
  }
  rv = pbl_settings_open_growable(file, storage->legacy_name, storage->max_size, PBL_KIB(8));
  return (rv < 0) ? rv : 1;
}

static int prv_legacy_delete(TimelineItemStorage *storage, const uint8_t *key, int key_len) {
  struct pbl_settings_file legacy;
  int rv = prv_legacy_open(storage, &legacy);
  if (rv <= 0) {
    return rv;
  }
  time_t modified;
  rv = pbl_settings_get_last_modified(&legacy, key, key_len, &modified);
  if (rv == 0) {
    rv = pbl_settings_delete(&legacy, key, key_len);
  } else if (rv == -ENOENT) {
    rv = 0;
  }
  pbl_settings_close(&legacy);
  return rv;
}

static bool prv_each_find_legacy_children(struct pbl_settings_file *file,
                                          struct pbl_settings_record *info, void *context) {
  FindChildrenInfo *find_info = context;
  if (!prv_is_time32_item(info)) {
    return true;
  }
  // The ids precede the timestamp, so are where they are in the current layout
  uint8_t ids[TIME32_IDS_SIZE];
  pbl_settings_read_val(file, ids, sizeof(ids));
  if (memcmp(ids + offsetof(SerializedTimelineItemHeader, common.parent_id), &find_info->parent_id,
             sizeof(Uuid)) == 0) {
    memcpy(&find_info->children_ids[find_info->num_children++],
           ids + offsetof(SerializedTimelineItemHeader, common.id), sizeof(Uuid));
  }
  return find_info->num_children < MAX_CHILDREN_PER_PIN;
}

static int prv_legacy_delete_with_parent(TimelineItemStorage *storage, const Uuid *parent_id) {
  struct pbl_settings_file legacy;
  int rv = prv_legacy_open(storage, &legacy);
  if (rv <= 0) {
    return rv;
  }
  FindChildrenInfo info = {.parent_id = *parent_id};
  rv = pbl_settings_each(&legacy, prv_each_find_legacy_children, &info);
  for (int i = 0; rv == 0 && i < info.num_children; ++i) {
    rv = pbl_settings_delete(&legacy, &info.children_ids[i], sizeof(Uuid));
  }
  pbl_settings_close(&legacy);
  return rv;
}

static bool prv_legacy_flush_filter_cb(void *key, size_t key_len, void *val, size_t val_len,
                                       void *context) {
  if (key_len != sizeof(Uuid) || val_len < TIMELINE_ITEM_HEADER_TIME32_SIZE) {
    return false;
  }
  // Flags are stored inverted
  const uint8_t flags = ((const uint8_t *)val)[TIME32_FLAGS_OFFSET];
  return (~flags & TimelineItemFlagFromWatch) != 0;
}

// Keeps the items created on the watch, which are still to be merged
static int prv_legacy_flush(TimelineItemStorage *storage) {
  struct pbl_settings_file legacy;
  int rv = prv_legacy_open(storage, &legacy);
  if (rv <= 0) {
    return rv;
  }
  rv = pbl_settings_rewrite_filtered(&legacy, prv_legacy_flush_filter_cb, nullptr);
  if (legacy.name != nullptr) {
    pbl_settings_close(&legacy);
  }
  if (rv < 0) {
    // Rather lose them than bring back the flushed items
    rv = pbl_fs_unlink(storage->legacy_name);
  }
  return rv;
}

void timeline_item_storage_deinit(TimelineItemStorage *storage) {
  pbl_settings_close(&storage->file);
}

int timeline_item_storage_compact(TimelineItemStorage *storage) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);
  int rv = pbl_settings_compact(&storage->file);
  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_insert(TimelineItemStorage *storage, const uint8_t *key, int key_len,
                                 const uint8_t *val, int val_len, bool mark_as_synced) {
  if (key_len != UUID_SIZE || val_len > PBL_SETTINGS_VAL_MAX_LEN ||
      val_len < (int)sizeof(SerializedTimelineItemHeader)) {
    return -EINVAL;
  }

  // Check that the layout has the correct items
  if (!timeline_item_verify_layout_serialized(val, val_len)) {
    PBL_LOG_WRN("Timeline item does not have the correct attributes");
    return -EINVAL;
  }

  SerializedTimelineItemHeader *hdr = (SerializedTimelineItemHeader *)val;
  // verify that the item isn't too old
  time_t now = pbl_realtime();
  time_t timestamp = timeline_item_get_tz_timestamp(&hdr->common);
  time_t end_timestamp = timestamp + hdr->common.duration * PBL_SEC_PER_MIN;
  if (end_timestamp < now - (time_t)storage->max_item_age) {
    PBL_LOG_WRN("Rejecting stale timeline item %ld seconds old", (long)(now - timestamp));
    return -ESTALE;
  }

  // Invert flags & status to store on flash.
  // TODO: avoid temporarily modifying the const val buffer.
  hdr->common.flags = ~hdr->common.flags;
  hdr->common.status = ~hdr->common.status;

  uint64_t lock_ticks = prv_storage_lock(storage, __func__);
  int rv = pbl_settings_set(&storage->file, key, key_len, val, val_len);

  // Restore flags & status
  hdr->common.flags = ~hdr->common.flags;
  hdr->common.status = ~hdr->common.status;

  if (mark_as_synced) {
    pbl_settings_mark_synced(&storage->file, key, key_len);
  }

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_get_len(TimelineItemStorage *storage, const uint8_t *key, int key_len) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  int rv = pbl_settings_get_len(&storage->file, key, key_len);

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_read(TimelineItemStorage *storage, const uint8_t *key, int key_len,
                               uint8_t *val_out, int val_len) {
  if (key_len != UUID_SIZE) {
    return -EINVAL;
  }

  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  int rv = pbl_settings_get(&storage->file, key, key_len, val_out, val_len);

  // Restore flags & status
  SerializedTimelineItemHeader *hdr = (SerializedTimelineItemHeader *)val_out;
  hdr->common.flags = ~hdr->common.flags;
  hdr->common.status = ~hdr->common.status;

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_get_from_settings_record(struct pbl_settings_file *file,
                                                   struct pbl_settings_record *info,
                                                   TimelineItem *item) {
  uint8_t *read_buf = pbl_zalloc_check(info->val_len);
  pbl_settings_read_val(file, read_buf, info->val_len);

  SerializedTimelineItemHeader *header = (SerializedTimelineItemHeader *)read_buf;
  // Restore flags & status
  header->common.flags = ~header->common.flags;
  header->common.status = ~header->common.status;
  uint8_t *payload = read_buf + sizeof(SerializedTimelineItemHeader);
  int rv = timeline_item_deserialize_item(item, header, payload) ? 0 : -EIO;

  pbl_free(read_buf);
  return rv;
}

int timeline_item_storage_set_status_bits(TimelineItemStorage *storage, const uint8_t *key,
                                          int key_len, uint8_t status) {
  if (key_len != UUID_SIZE) {
    return -EINVAL;
  }

  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  int offset = offsetof(SerializedTimelineItemHeader, common.status);
  // Invert status to store on flash
  status = ~status;
  int rv = pbl_settings_set_byte(&storage->file, key, key_len, offset, status);

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_delete(TimelineItemStorage *storage, const uint8_t *key, int key_len) {
  if (key_len != UUID_SIZE) {
    return -EINVAL;
  }

  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  // Not migrated yet: a later attempt must not bring it back
  int rv = prv_legacy_delete(storage, key, key_len);
  if (rv == 0) {
    rv = pbl_settings_delete(&storage->file, key, key_len);
  }

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

int timeline_item_storage_mark_synced(TimelineItemStorage *storage, const uint8_t *key,
                                      int key_len) {
  if (key_len == 0) {
    return -EINVAL;
  }

  uint64_t lock_ticks = prv_storage_lock(storage, __func__);

  int rv = pbl_settings_mark_synced(&storage->file, key, key_len);

  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}

static bool prv_flush_filter_cb(void *key, size_t key_len, void *val, size_t val_len,
                                void *context) {
  if (key_len != sizeof(Uuid) || val_len < sizeof(SerializedTimelineItemHeader)) {
    return false;
  }

  // Flags are stored inverted
  const SerializedTimelineItemHeader *hdr = val;
  return (~hdr->common.flags & TimelineItemFlagFromWatch) != 0;
}

int timeline_item_storage_flush(TimelineItemStorage *storage) {
  uint64_t lock_ticks = prv_storage_lock(storage, __func__);
  // Not migrated yet: a later attempt must not bring back flushed items
  int rv = prv_legacy_flush(storage);
  if (rv == 0) {
    rv = pbl_settings_rewrite_filtered(&storage->file, prv_flush_filter_cb, nullptr);
  }
  prv_storage_unlock(storage, lock_ticks, __func__);
  return rv;
}
