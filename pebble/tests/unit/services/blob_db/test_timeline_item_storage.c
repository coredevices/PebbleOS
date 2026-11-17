/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>
#include <pbl/util/units.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/timeline_item_storage.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_session.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <stubs_pbl_malloc.h>

// Stubs
////////////////////////////////////////////////////////////////
const char *timeline_get_private_data_source(Uuid *parent_id) {
  return nullptr;
}

// Fixture
////////////////////////////////////////////////////////////////
#define FILE_NAME        "/items64"
#define LEGACY_FILE_NAME "/items"
#define MAX_SIZE         PBL_KIB(40)
#define MAX_AGE          (3 * PBL_SEC_PER_DAY)

// 2065, past what a signed 32-bit time holds
#define TIME_PAST_2038 ((time_t)3000000000LL)

static TimelineItemStorage s_storage;

PBL_TEST_SETUP(timeline_item_storage) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_realtime_set(TIME_PAST_2038 - PBL_SEC_PER_DAY);
  stub_pbl_malloc_set_max_size(0);
}

PBL_TEST_TEARDOWN(timeline_item_storage) {
  timeline_item_storage_deinit(&s_storage);
}

static TimelineItem prv_item(uint8_t n, time_t timestamp, bool from_watch) {
  return (TimelineItem){
    .header = {
      .id =
          {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
           n},
      .parent_id =
          {0xff, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
           0x01},
      .timestamp = timestamp,
      .duration = 30,
      .type = TimelineItemTypePin,
      .layout = LayoutIdTest,
      .from_watch = from_watch,
    },
  };
}

//! An item as earlier firmware stored it: 32-bit header, flags and status inverted
static size_t prv_serialize_legacy(const TimelineItem *src, uint8_t *buf) {
  TimelineItem item = *src;
  SerializedTimelineItemHeader hdr;
  timeline_item_serialize_header(&item, &hdr);
  memcpy(buf, &hdr, sizeof(hdr));
  const size_t len = timeline_item_serialized_narrow(buf, sizeof(hdr));
  buf[offsetof(CommonTimelineItemHeader, flags) - 4] ^= 0xff;
  buf[offsetof(CommonTimelineItemHeader, status) - 4] ^= 0xff;
  return len;
}

static void prv_write_legacy(struct pbl_settings_file *file, const TimelineItem *item,
                             time_t modified, bool synced) {
  uint8_t buf[sizeof(SerializedTimelineItemHeader)];
  const size_t len = prv_serialize_legacy(item, buf);
  pbl_test_assert_eq(
      pbl_settings_set_with_timestamp(file, &item->header.id, sizeof(Uuid), buf, len, modified), 0);
  if (synced) {
    pbl_test_assert_eq(pbl_settings_mark_synced(file, &item->header.id, sizeof(Uuid)), 0);
  }
}

static void prv_assert_item(const TimelineItem *expected) {
  SerializedTimelineItemHeader hdr = {};
  pbl_test_assert_eq(timeline_item_storage_read(&s_storage, (const uint8_t *)&expected->header.id,
                                                sizeof(Uuid), (uint8_t *)&hdr, sizeof(hdr)),
                     0);
  TimelineItem item = {};
  timeline_item_deserialize_header(&item, &hdr);
  pbl_test_assert(item.header.timestamp == expected->header.timestamp);
  pbl_test_assert_eq(item.header.duration, expected->header.duration);
  pbl_test_assert_eq(item.header.layout, expected->header.layout);
  pbl_test_assert_eq(item.header.type, expected->header.type);
  pbl_test_assert_eq(item.header.from_watch, expected->header.from_watch);
  pbl_test_assert_eq(item.header.status, expected->header.status);
}

typedef struct {
  Uuid id;
  bool dirty;
  time_t last_modified;
  int count;
} RecordInfo;

static bool prv_find_record_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                               void *context) {
  RecordInfo *record = context;
  if (info->key_len == sizeof(Uuid) && info->val_len > 0) {
    record->count++;
    Uuid id;
    pbl_settings_read_key(file, &id, sizeof(id));
    if (uuid_equal(&id, &record->id)) {
      record->dirty = info->dirty;
      record->last_modified = info->last_modified;
    }
  }
  return true;
}

static RecordInfo prv_record(const TimelineItem *item) {
  RecordInfo record = {.id = item->header.id};
  timeline_item_storage_each(&s_storage, prv_find_record_cb, &record);
  return record;
}

static bool prv_file_exists(const char *name) {
  struct pbl_fs_dirent entry;
  return pbl_fs_stat(name, &entry) == 0;
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(timeline_item_storage, migrate_legacy_file) {
  const TimelineItem synced = prv_item(1, TIME_PAST_2038, false);
  const TimelineItem dirty = prv_item(2, TIME_PAST_2038 + 3600, true);
  struct pbl_settings_file legacy;
  pbl_test_assert_eq(pbl_settings_open_growable(&legacy, LEGACY_FILE_NAME, MAX_SIZE, PBL_KIB(8)),
                     0);
  prv_write_legacy(&legacy, &synced, 1000000000, true);
  prv_write_legacy(&legacy, &dirty, 1100000000, false);
  pbl_settings_close(&legacy);

  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);

  prv_assert_item(&synced);
  prv_assert_item(&dirty);
  // Sync state and modification times are kept
  RecordInfo record = prv_record(&synced);
  pbl_test_assert_eq(record.count, 2);
  pbl_test_assert(!record.dirty);
  pbl_test_assert(record.last_modified == 1000000000);
  record = prv_record(&dirty);
  pbl_test_assert(record.dirty);
  pbl_test_assert(record.last_modified == 1100000000);

  // Earlier firmware never sees 64-bit items
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));
  pbl_test_assert(prv_file_exists(FILE_NAME));

  // Nothing left to migrate at the next boot
  timeline_item_storage_deinit(&s_storage);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  prv_assert_item(&synced);
  prv_assert_item(&dirty);
}

static bool prv_insert(const TimelineItem *src, bool synced) {
  TimelineItem item = *src;
  SerializedTimelineItemHeader hdr;
  timeline_item_serialize_header(&item, &hdr);
  return timeline_item_storage_insert(&s_storage, (uint8_t *)&src->header.id, sizeof(Uuid),
                                      (uint8_t *)&hdr, sizeof(hdr), synced) == 0;
}

static void prv_set_modified(const TimelineItem *item, time_t modified) {
  // Rewrites the record as is, with the given time
  SerializedTimelineItemHeader hdr;
  pbl_test_assert_eq(
      pbl_settings_get(&s_storage.file, &item->header.id, sizeof(Uuid), &hdr, sizeof(hdr)), 0);
  const RecordInfo record = prv_record(item);
  pbl_test_assert_eq(pbl_settings_set_with_timestamp(&s_storage.file, &item->header.id,
                                                     sizeof(Uuid), &hdr, sizeof(hdr), modified),
                     0);
  if (!record.dirty) {
    pbl_test_assert_eq(pbl_settings_mark_synced(&s_storage.file, &item->header.id, sizeof(Uuid)),
                       0);
  }
}

static bool prv_has(const TimelineItem *item) {
  return timeline_item_storage_get_len(&s_storage, (uint8_t *)&item->header.id, sizeof(Uuid)) > 0;
}

static bool prv_delete(const TimelineItem *item) {
  return timeline_item_storage_delete(&s_storage, (uint8_t *)&item->header.id, sizeof(Uuid)) == 0;
}

PBL_TEST(timeline_item_storage, reappeared_legacy_file) {
  // Earlier firmware ran again after the migration, and wrote the legacy file anew
  const TimelineItem kept = prv_item(1, TIME_PAST_2038, false);
  const TimelineItem deleted = prv_item(2, TIME_PAST_2038, false);
  TimelineItem updated = prv_item(3, TIME_PAST_2038, false);
  const TimelineItem unsynced = prv_item(4, TIME_PAST_2038, true);
  TimelineItem unsynced_later = prv_item(5, TIME_PAST_2038, true);
  const TimelineItem added = prv_item(6, TIME_PAST_2038, false);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  pbl_test_assert(prv_insert(&kept, true));
  pbl_test_assert(prv_insert(&deleted, true));
  pbl_test_assert(prv_insert(&updated, true));
  pbl_test_assert(prv_insert(&unsynced, false));
  pbl_test_assert(prv_insert(&unsynced_later, false));
  prv_set_modified(&unsynced_later, 2000000000);
  timeline_item_storage_deinit(&s_storage);

  struct pbl_settings_file legacy;
  pbl_test_assert_eq(pbl_settings_open_growable(&legacy, LEGACY_FILE_NAME, MAX_SIZE, PBL_KIB(8)),
                     0);
  prv_write_legacy(&legacy, &kept, 1000000000, true);
  updated.header.duration = 10;
  const time_t now = pbl_realtime();
  prv_write_legacy(&legacy, &updated, now + 10, true);
  prv_write_legacy(&legacy, &added, now + 10, true);
  TimelineItem unsynced_older = unsynced_later;
  unsynced_older.header.duration = 10;
  prv_write_legacy(&legacy, &unsynced_older, 1000000000, true);
  pbl_settings_close(&legacy);

  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  // The legacy file speaks for the synced items: the copy there wins, even if older
  prv_assert_item(&kept);
  pbl_test_assert(prv_record(&kept).last_modified == 1000000000);
  prv_assert_item(&updated);
  prv_assert_item(&added);
  pbl_test_assert(!prv_has(&deleted));
  // Of an unsynced one, the later modified copy
  prv_assert_item(&unsynced);
  pbl_test_assert(prv_record(&unsynced).dirty);
  prv_assert_item(&unsynced_later);
  pbl_test_assert(prv_record(&unsynced_later).dirty);
  pbl_test_assert_eq(prv_record(&kept).count, 5);
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));
}

//! A legacy file of a small item and one whose widening fails while @p max_malloc is set
static void prv_write_failing_legacy(const TimelineItem *small, const TimelineItem *big) {
  struct pbl_settings_file legacy;
  pbl_test_assert_eq(pbl_settings_open_growable(&legacy, LEGACY_FILE_NAME, MAX_SIZE, PBL_KIB(8)),
                     0);
  prv_write_legacy(&legacy, small, 1000000000, true);
  uint8_t buf[200] = {};
  prv_serialize_legacy(big, buf);
  pbl_test_assert_eq(pbl_settings_set(&legacy, &big->header.id, sizeof(Uuid), buf, sizeof(buf)), 0);
  pbl_settings_close(&legacy);
}

//! Migrates a legacy file whose big item cannot be widened
static void prv_init_failing(void) {
  stub_pbl_malloc_set_max_size(202);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  stub_pbl_malloc_set_max_size(0);
  pbl_test_assert(prv_file_exists(LEGACY_FILE_NAME));
}

static void prv_reinit(void) {
  timeline_item_storage_deinit(&s_storage);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
}

PBL_TEST(timeline_item_storage, failed_migration_keeps_new_items) {
  const TimelineItem small = prv_item(1, TIME_PAST_2038, false);
  const TimelineItem big = prv_item(2, TIME_PAST_2038, false);
  const TimelineItem added = prv_item(3, TIME_PAST_2038, false);
  prv_write_failing_legacy(&small, &big);
  prv_init_failing();
  // The small item came first
  prv_assert_item(&small);
  pbl_test_assert(prv_file_exists(FILE_NAME "-merging"));

  // The storage is usable meanwhile
  pbl_test_assert(prv_insert(&added, true));
  TimelineItem small_updated = small;
  small_updated.header.duration = 10;
  pbl_test_assert(prv_insert(&small_updated, true));

  // The next attempt completes the migration and keeps what was added or updated since
  prv_reinit();
  prv_assert_item(&small_updated);
  prv_assert_item(&added);
  pbl_test_assert_eq(
      timeline_item_storage_get_len(&s_storage, (uint8_t *)&big.header.id, sizeof(Uuid)), 200 + 4);
  pbl_test_assert_eq(prv_record(&added).count, 3);
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));
  pbl_test_assert(!prv_file_exists(FILE_NAME "-merging"));

  // Also later on
  prv_reinit();
  prv_assert_item(&small_updated);
  prv_assert_item(&added);
}

PBL_TEST(timeline_item_storage, failed_migration_delete_retry) {
  const TimelineItem small = prv_item(1, TIME_PAST_2038, false);
  const TimelineItem big = prv_item(2, TIME_PAST_2038, false);
  prv_write_failing_legacy(&small, &big);
  prv_init_failing();

  // Deleted once migrated, and before
  pbl_test_assert(prv_has(&small));
  pbl_test_assert(prv_delete(&small));
  pbl_test_assert(!prv_has(&big));
  pbl_test_assert(prv_delete(&big));

  prv_reinit();
  pbl_test_assert(!prv_has(&small));
  pbl_test_assert(!prv_has(&big));
  pbl_test_assert_eq(prv_record(&small).count, 0);
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));
}

PBL_TEST(timeline_item_storage, failed_migration_delete_with_parent_retry) {
  const TimelineItem small = prv_item(1, TIME_PAST_2038, false);
  const TimelineItem big = prv_item(2, TIME_PAST_2038, false);
  prv_write_failing_legacy(&small, &big);
  prv_init_failing();

  pbl_test_assert_eq(
      timeline_item_storage_delete_with_parent(&s_storage, &small.header.parent_id, nullptr), 0);
  pbl_test_assert(!prv_has(&small));

  prv_reinit();
  pbl_test_assert_eq(prv_record(&small).count, 0);
}

PBL_TEST(timeline_item_storage, failed_migration_flush_keeps_watch_items) {
  const TimelineItem small = prv_item(1, TIME_PAST_2038, false);
  const TimelineItem big = prv_item(2, TIME_PAST_2038, false);
  const TimelineItem watch_item = prv_item(3, TIME_PAST_2038, true);
  prv_write_failing_legacy(&small, &big);
  struct pbl_settings_file legacy;
  pbl_test_assert_eq(pbl_settings_open_growable(&legacy, LEGACY_FILE_NAME, MAX_SIZE, PBL_KIB(8)),
                     0);
  // Not synced yet, and placed after the big item, so not migrated
  prv_write_legacy(&legacy, &watch_item, 1000000000, false);
  pbl_settings_close(&legacy);
  prv_init_failing();
  pbl_test_assert(!prv_has(&watch_item));

  // A flush from the phone is not undone by the next attempt, which brings the watch item
  pbl_test_assert_eq(timeline_item_storage_flush(&s_storage), 0);
  prv_reinit();
  prv_assert_item(&watch_item);
  pbl_test_assert(prv_record(&watch_item).dirty);
  pbl_test_assert_eq(prv_record(&watch_item).count, 1);
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));
}

//! Writes @p count header-only items to the legacy file, until it is full if @p count is 0
static int prv_fill_legacy(int max_size, int count) {
  struct pbl_settings_file legacy;
  pbl_test_assert_eq(pbl_settings_open_growable(&legacy, LEGACY_FILE_NAME, max_size, PBL_KIB(8)),
                     0);
  int i = 0;
  for (; count == 0 || i < count; i++) {
    TimelineItem item = prv_item(i, TIME_PAST_2038 + i, false);
    item.header.id.byte14 = i >> 8;
    item.header.id.byte13 = 0x80;
    uint8_t buf[sizeof(SerializedTimelineItemHeader)];
    const size_t len = prv_serialize_legacy(&item, buf);
    const int rv = pbl_settings_set(&legacy, &item.header.id, sizeof(Uuid), buf, len);
    if (count == 0 && rv != 0) {
      break;
    }
    pbl_test_assert_eq(rv, 0);
  }
  pbl_settings_close(&legacy);
  return i;
}

static void prv_assert_filled(int count) {
  for (int i = 0; i < count; i++) {
    TimelineItem item = prv_item(i, TIME_PAST_2038 + i, false);
    item.header.id.byte14 = i >> 8;
    item.header.id.byte13 = 0x80;
    prv_assert_item(&item);
  }
}

PBL_TEST(timeline_item_storage, merge_into_small_existing_file) {
  // A storage file created at the smallest size, then merged a larger legacy file into
  const TimelineItem unsynced = prv_item(1, TIME_PAST_2038, true);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  pbl_test_assert(prv_insert(&unsynced, false));
  timeline_item_storage_deinit(&s_storage);
  const int count = prv_fill_legacy(MAX_SIZE, 200);

  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  pbl_test_assert(s_storage.file.used_space > PBL_KIB(8));
  prv_assert_filled(count);
  prv_assert_item(&unsynced);
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));

  // The file is sound, and still takes items
  const TimelineItem added = prv_item(2, TIME_PAST_2038, false);
  pbl_test_assert(prv_insert(&added, true));
  prv_reinit();
  prv_assert_filled(count);
  prv_assert_item(&unsynced);
  prv_assert_item(&added);
  pbl_test_assert_eq(prv_record(&added).count, count + 2);
}

PBL_TEST(timeline_item_storage, migrate_full_legacy_file) {
  // A growable file filled to the maximum of earlier firmware, which the wider items exceed
  const int legacy_max_size = PBL_KIB(12);
  const int max_size = legacy_max_size * 9 / 8;
  const int count = prv_fill_legacy(legacy_max_size, 0);
  pbl_test_assert(count > 100);

  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, max_size, MAX_AGE);
  prv_assert_filled(count);
  pbl_test_assert_eq(prv_record(&(TimelineItem){}).count, count);
  pbl_test_assert(!prv_file_exists(LEGACY_FILE_NAME));

  // Opened as usual, the file still takes items
  timeline_item_storage_deinit(&s_storage);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, max_size, MAX_AGE);
  prv_assert_filled(count);
  const TimelineItem added = prv_item(1, TIME_PAST_2038, false);
  pbl_test_assert(prv_insert(&added, true));
  pbl_test_assert_eq(prv_record(&added).count, count + 1);
}

PBL_TEST(timeline_item_storage, flush_and_reinit) {
  const TimelineItem watch_item = prv_item(1, TIME_PAST_2038, true);
  const TimelineItem phone_item = prv_item(2, TIME_PAST_2038, false);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  pbl_test_assert(prv_insert(&watch_item, false));
  pbl_test_assert(prv_insert(&phone_item, true));

  pbl_test_assert_eq(timeline_item_storage_flush(&s_storage), 0);
  timeline_item_storage_deinit(&s_storage);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);

  // Read as stored, not widened a second time
  prv_assert_item(&watch_item);
  pbl_test_assert_eq(prv_record(&watch_item).count, 1);

  // Items inserted after the flush are kept as they are too
  pbl_test_assert(prv_insert(&phone_item, true));
  timeline_item_storage_deinit(&s_storage);
  timeline_item_storage_init(&s_storage, FILE_NAME, LEGACY_FILE_NAME, MAX_SIZE, MAX_AGE);
  prv_assert_item(&phone_item);
}
