/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pebble/services/blob_db/chat_db.h>

#include <pbl_test.h>

#include <fake_kernel_services_notifications.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>

static const uint8_t s_chat_key[] = {'C', 1, 2, 3, 4, 5, 6, 7, 8};
static const uint8_t s_chat[] = {
  2,          // version
  0x01,       // flags: group
  0,          // network: Beeper
  3,    0,    // unread
  0x10, 0, 0, 0, // last activity
  0x20, 0, 0, 0, // synced
  4,    'T', 'a', 'z', '!', // title
  2,    'h', 'i', // preview
  0,    // address
};

static const uint8_t s_message_key[] = {'M', 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9, 9, 9, 9, 9, 9};
static const uint8_t s_message[] = {
  2,             // version
  0x01,          // flags: outgoing
  0x30, 0, 0, 0, // time
  2,    '4', '2', // id
  3,    'A', 'n', 'n', // sender
  5,    0,   'h', 'e', 'l', 'l', 'o', // text
  0,    // reactions
  0,    // reply sender
  0,    // reply text
};

static const uint8_t s_features_key[] = {'F', 0};
static const uint8_t s_features[] = {2, 5, 'r', 'e', 'a', 'c', 't'};

// The spec's shared test vectors (docs/superpowers/specs/2026-11-24-chat-networks-design.md in
// pebble-apps); CoreApp's codec test writes the same bytes.
static const uint8_t s_v_key[] = {'V'};
static const uint8_t s_v[] = {0x02, 0x02, 0x07, 0x00, 0x00, 0x00};
static const uint8_t s_sms_features_key[] = {'F', 1};
static const uint8_t s_sms_features[] = {0x02, 0x0d, 's', 'e', 'a', 'r', 'c', 'h', '_',
                                         'p', 'e', 'o', 'p', 'l', 'e'};
static const uint8_t s_sms_chat[] = {0x02, 0x00, 0x01, 0x03, 0x00, 0x00, 0xe1, 0xf5, 0x05,
                                     0x00, 0xe1, 0xf5, 0x05, 0x03, 'A', 'n', 'n', 0x02, 'h', 'i',
                                     0x0c, '+', '1', '4', '1', '5', '5', '5', '5', '0', '1', '2',
                                     '3'};
static const uint8_t s_fav_key[] = {'P', 1, 2, 3, 4, 5, 6, 7, 8};
static const uint8_t s_fav[] = {0x02, 0x01, 0x03, 'M', 'o', 'm', 0x0c, '+', '1', '4', '1',
                                '5', '5', '5', '5', '0', '1', '2', '3'};

PBL_TEST_SETUP(chat_db) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  chat_db_init();
}

PBL_TEST_TEARDOWN(chat_db) {}

PBL_TEST(chat_db, insert_and_read_chat) {
  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key), s_chat, sizeof(s_chat)), 0);
  pbl_test_assert_eq(chat_db_get_len(s_chat_key, sizeof(s_chat_key)), sizeof(s_chat));
  uint8_t buf[sizeof(s_chat)];
  pbl_test_assert_eq(chat_db_read(s_chat_key, sizeof(s_chat_key), buf, sizeof(buf)), 0);
  ChatDbChat chat;
  pbl_test_assert(chat_db_parse_chat(buf, sizeof(buf), &chat));
  pbl_test_assert_eq(chat.flags, ChatDbChatFlagGroup);
  pbl_test_assert_eq(chat.unread_count, 3);
  pbl_test_assert_eq(chat.last_activity, 0x10);
  pbl_test_assert_eq(chat.synced, 0x20);
  pbl_test_assert_eq(chat.title.len, 4);
  pbl_test_assert(memcmp(chat.title.str, "Taz!", 4) == 0);
  pbl_test_assert_eq(chat.preview.len, 2);
}

PBL_TEST(chat_db, insert_and_parse_message) {
  pbl_test_assert_eq(
      chat_db_insert(s_message_key, sizeof(s_message_key), s_message, sizeof(s_message)), 0);
  ChatDbMessage m;
  pbl_test_assert(chat_db_parse_message(s_message, sizeof(s_message), &m));
  pbl_test_assert_eq(m.flags, ChatDbMessageFlagOutgoing);
  pbl_test_assert_eq(m.time, 0x30);
  pbl_test_assert_eq(m.id.len, 2);
  pbl_test_assert_eq(m.text.len, 5);
  pbl_test_assert(memcmp(m.text.str, "hello", 5) == 0);
  pbl_test_assert_eq(m.reply_text.len, 0);
}

PBL_TEST(chat_db, features) {
  pbl_test_assert_eq(
      chat_db_insert(s_features_key, sizeof(s_features_key), s_features, sizeof(s_features)), 0);
  pbl_test_assert_eq(
      chat_db_insert(s_features_key, sizeof(s_features_key), s_features, sizeof(s_features) - 1),
      -EINVAL);
}

PBL_TEST(chat_db, rejects_bad_records) {
  const uint8_t unknown_kind[] = {'X', 1, 2, 3, 4, 5, 6, 7, 8};
  pbl_test_assert_eq(chat_db_insert(unknown_kind, sizeof(unknown_kind), s_chat, sizeof(s_chat)),
                    -EINVAL);
  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key) - 1, s_chat, sizeof(s_chat)),
                    -EINVAL);
  // Truncated: the preview's length byte claims more than is there.
  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key), s_chat, sizeof(s_chat) - 1),
                    -EINVAL);
  uint8_t wrong_version[sizeof(s_chat)];
  memcpy(wrong_version, s_chat, sizeof(s_chat));
  wrong_version[0] = 1;  // v1 rows are refused: the phone wipes and resends them
  pbl_test_assert_eq(
      chat_db_insert(s_chat_key, sizeof(s_chat_key), wrong_version, sizeof(wrong_version)),
      -EINVAL);
  // A chat value under a message key.
  pbl_test_assert_eq(chat_db_insert(s_message_key, sizeof(s_message_key), s_chat, sizeof(s_chat)),
                    -EINVAL);
  pbl_test_assert_eq(
      chat_db_insert(s_message_key, sizeof(s_message_key), s_message, sizeof(s_message) - 1),
      -EINVAL);
}

static bool prv_count(const uint8_t *key, int key_len, const uint8_t *val, int val_len,
                      void *context) {
  (*(int *)context)++;
  return true;
}

PBL_TEST(chat_db, each_and_flush) {
  chat_db_insert(s_chat_key, sizeof(s_chat_key), s_chat, sizeof(s_chat));
  chat_db_insert(s_message_key, sizeof(s_message_key), s_message, sizeof(s_message));
  int count = 0;
  chat_db_each(prv_count, &count);
  pbl_test_assert_eq(count, 2);

  pbl_test_assert_eq(chat_db_delete(s_chat_key, sizeof(s_chat_key)), 0);
  count = 0;
  chat_db_each(prv_count, &count);
  pbl_test_assert_eq(count, 1);

  chat_db_flush();
  count = 0;
  chat_db_each(prv_count, &count);
  pbl_test_assert_eq(count, 0);
}

PBL_TEST(chat_db, meta_presence_and_empty_flush) {
  // Nothing written yet: no meta, the check leaves no file and a flush still succeeds
  struct pbl_fs_dirent entry;
  pbl_test_assert(!chat_db_has_meta());
  pbl_test_assert_eq(pbl_fs_stat("/chatdb", &entry), -ENOENT);
  pbl_test_assert_eq(chat_db_flush(), 0);

  pbl_test_assert_eq(chat_db_insert(s_v_key, sizeof(s_v_key), s_v, sizeof(s_v)), 0);
  pbl_test_assert(chat_db_has_meta());
  pbl_test_assert_eq(chat_db_flush(), 0);
  pbl_test_assert(!chat_db_has_meta());
}

PBL_TEST(chat_db, v2_vectors) {
  pbl_test_assert_eq(chat_db_insert(s_v_key, sizeof(s_v_key), s_v, sizeof(s_v)), 0);
  ChatDbMeta meta;
  pbl_test_assert(chat_db_parse_meta(s_v, sizeof(s_v), &meta));
  pbl_test_assert_eq(meta.schema, CHAT_DB_VERSION);
  pbl_test_assert_eq(meta.epoch, 7);

  pbl_test_assert_eq(chat_db_insert(s_sms_features_key, sizeof(s_sms_features_key),
                                   s_sms_features, sizeof(s_sms_features)), 0);
  ChatDbStr features;
  pbl_test_assert(chat_db_parse_features(s_sms_features, sizeof(s_sms_features), &features));
  pbl_test_assert_eq(features.len, 13);
  pbl_test_assert(memcmp(features.str, "search_people", 13) == 0);

  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key), s_sms_chat,
                                   sizeof(s_sms_chat)), 0);
  ChatDbChat chat;
  pbl_test_assert(chat_db_parse_chat(s_sms_chat, sizeof(s_sms_chat), &chat));
  pbl_test_assert_eq(chat.network, ChatDbNetworkSms);
  pbl_test_assert_eq(chat.unread_count, 3);
  pbl_test_assert_eq(chat.last_activity, 100000000);
  pbl_test_assert_eq(chat.address.len, 12);
  pbl_test_assert(memcmp(chat.address.str, "+14155550123", 12) == 0);

  pbl_test_assert_eq(chat_db_insert(s_fav_key, sizeof(s_fav_key), s_fav, sizeof(s_fav)), 0);
  ChatDbFavorite fav;
  pbl_test_assert(chat_db_parse_favorite(s_fav, sizeof(s_fav), &fav));
  pbl_test_assert_eq(fav.network, ChatDbNetworkSms);
  pbl_test_assert_eq(fav.name.len, 3);
  pbl_test_assert(memcmp(fav.name.str, "Mom", 3) == 0);
  pbl_test_assert_eq(fav.address.len, 12);
  pbl_test_assert_eq(fav.order, 0);

  uint8_t ordered[sizeof(s_fav) + 1];
  memcpy(ordered, s_fav, sizeof(s_fav));
  ordered[sizeof(s_fav)] = 5;
  pbl_test_assert(chat_db_parse_favorite(ordered, sizeof(ordered), &fav));
  pbl_test_assert_eq(fav.order, 5);
}

PBL_TEST(chat_db, v2_rejects_bad_keys) {
  const uint8_t bare_features_key[] = {'F'};
  pbl_test_assert_eq(chat_db_insert(bare_features_key, sizeof(bare_features_key), s_features,
                                   sizeof(s_features)), -EINVAL);
  const uint8_t long_v_key[] = {'V', 0};
  pbl_test_assert_eq(chat_db_insert(long_v_key, sizeof(long_v_key), s_v, sizeof(s_v)), -EINVAL);
  pbl_test_assert_eq(chat_db_insert(s_fav_key, sizeof(s_fav_key), s_fav, sizeof(s_fav) - 1),
                    -EINVAL);
}

static ChatDbStr prv_str(const char *s) {
  return (ChatDbStr){ .str = s, .len = strlen(s) };
}

PBL_TEST(chat_db, text_in_notification) {
  pbl_test_assert(chat_db_text_in_notification(prv_str("see you at 5"), "see you at 5"));
  pbl_test_assert(chat_db_text_in_notification(prv_str("see you at 5"), "Alice: see you at 5"));
  pbl_test_assert(chat_db_text_in_notification(prv_str("new"), "old\nBob: new"));
  pbl_test_assert(chat_db_text_in_notification(prv_str("a long message that was cut"),
                                         "a long message\xe2\x80\xa6"));
  pbl_test_assert(chat_db_text_in_notification(prv_str("a long message that was cut"),
                                         "Alice: a long message\xe2\x80\xa6"));
  // A message of several lines is the whole body, not its last line
  pbl_test_assert(chat_db_text_in_notification(prv_str("Meet tomorrow\nok"), "Meet tomorrow\nok"));
  // Another message, or only part of this one, is not a match
  pbl_test_assert(!chat_db_text_in_notification(prv_str("ok"), "not ok"));
  pbl_test_assert(!chat_db_text_in_notification(prv_str("see you at 5"), "see you"));
  pbl_test_assert(!chat_db_text_in_notification(prv_str("hi"), "Alice: hello"));
  pbl_test_assert(!chat_db_text_in_notification(prv_str("new"), "Bob: new\nold"));
  pbl_test_assert(!chat_db_text_in_notification(prv_str("x"), ""));
  pbl_test_assert(!chat_db_text_in_notification(prv_str("a long message"), "a lo\xe2\x80\xa6"));
  pbl_test_assert(!chat_db_text_in_notification(prv_str(""), "x"));
}

PBL_TEST(chat_db, hold) {
  static const uint8_t key[] = {CHAT_DB_KIND_HOLD};
  // version, until 1000, "com.automattic.beeper,com.tencent.xin"
  uint8_t val[64] = {CHAT_DB_VERSION, 0xe8, 0x03, 0x00, 0x00};
  const char apps[] = "com.automattic.beeper,com.tencent.xin";
  val[5] = sizeof(apps) - 1;
  memcpy(&val[6], apps, sizeof(apps) - 1);
  pbl_test_assert_eq(chat_db_insert(key, sizeof(key), val, 6 + sizeof(apps) - 1), 0);
  pbl_test_assert(chat_db_is_held("com.tencent.xin", 15, 999));
  pbl_test_assert(chat_db_is_held("com.automattic.beeper", 21, 999));
  pbl_test_assert(!chat_db_is_held("com.tencent.xin", 15, 1000));  // the lease ran out
  pbl_test_assert(!chat_db_is_held("com.tencent", 11, 999));
  pbl_test_assert(!chat_db_is_held("com.apple.MobileSMS", 19, 999));
}

PBL_TEST(chat_db, avatar_cache) {
  const uint8_t *chat = &s_chat_key[1];
  const uint8_t pic[] = {1, 2, 3, 4, 5};
  uint8_t out[sizeof(pic)];
  pbl_test_assert_eq(chat_db_avatar_write(chat, 36, 1000, pic, sizeof(pic)), -ENOENT);  // no chat row
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 0, NULL, 0), -ENOENT);
  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key), s_chat, sizeof(s_chat)), 0);
  pbl_test_assert_eq(chat_db_avatar_write(chat, 0, 1000, pic, sizeof(pic)), -EINVAL);
  pbl_test_assert_eq(chat_db_avatar_write(chat, 36, 1000, pic, sizeof(pic)), 0);
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 0, NULL, 0), (int)sizeof(pic));
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 1000, out, sizeof(out)), (int)sizeof(pic));
  pbl_test_assert(memcmp(out, pic, sizeof(pic)) == 0);
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 0, out, 2), -ENOBUFS);
  pbl_test_assert_eq(chat_db_avatar_read(chat, 40, 0, NULL, 0), -ENOENT);  // other size
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 1001, NULL, 0), -ENOENT);  // too old

  const uint8_t newer[] = {9, 9};
  pbl_test_assert_eq(chat_db_avatar_write(chat, 36, 2000, newer, sizeof(newer)), 0);
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 2000, out, sizeof(out)), (int)sizeof(newer));
  pbl_test_assert(memcmp(out, newer, sizeof(newer)) == 0);
}

PBL_TEST(chat_db, avatar_outlives_chat) {
  const uint8_t *chat = &s_chat_key[1];
  const uint8_t pic[] = {1, 2, 3};
  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key), s_chat, sizeof(s_chat)), 0);
  pbl_test_assert_eq(chat_db_avatar_write(chat, 36, 1, pic, sizeof(pic)), 0);
  pbl_test_assert_eq(chat_db_delete(s_chat_key, sizeof(s_chat_key)), 0);
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 0, NULL, 0), (int)sizeof(pic));
  pbl_test_assert_eq(chat_db_flush(), 0);  // an orphan goes too
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 0, NULL, 0), -ENOENT);

  const uint8_t other_key[] = {'C', 9, 9, 9, 9, 9, 9, 9, 9};
  const uint8_t *other = &other_key[1];
  pbl_test_assert_eq(chat_db_insert(s_chat_key, sizeof(s_chat_key), s_chat, sizeof(s_chat)), 0);
  pbl_test_assert_eq(chat_db_insert(other_key, sizeof(other_key), s_chat, sizeof(s_chat)), 0);
  pbl_test_assert_eq(chat_db_avatar_write(chat, 36, 1, pic, sizeof(pic)), 0);
  pbl_test_assert_eq(chat_db_avatar_write(other, 36, 1, pic, sizeof(pic)), 0);
  pbl_test_assert_eq(chat_db_flush(), 0);
  pbl_test_assert_eq(chat_db_avatar_read(chat, 36, 0, NULL, 0), -ENOENT);
  pbl_test_assert_eq(chat_db_avatar_read(other, 36, 0, NULL, 0), -ENOENT);
}

static void prv_chat_key(uint8_t *key, int i) {
  memset(key, 0, 1 + CHAT_DB_CHAT_KEY_LEN);
  key[0] = CHAT_DB_KIND_CHAT;
  key[1] = i;
  key[2] = i >> 8;
}

static int prv_save_avatar(int i, uint32_t now) {
  uint8_t key[1 + CHAT_DB_CHAT_KEY_LEN];
  prv_chat_key(key, i);
  const uint8_t pic[] = {1, 2, 3};
  pbl_test_assert_eq(chat_db_insert(key, sizeof(key), s_chat, sizeof(s_chat)), 0);
  return chat_db_avatar_write(&key[1], 36, now, pic, sizeof(pic));
}

static bool prv_has_avatar(int i) {
  uint8_t key[1 + CHAT_DB_CHAT_KEY_LEN];
  prv_chat_key(key, i);
  return chat_db_avatar_read(&key[1], 36, 0, NULL, 0) > 0;
}

PBL_TEST(chat_db, avatar_evicts_oldest) {
  for (int i = 0; i < 100; i++) {
    pbl_test_assert_eq(prv_save_avatar(i, i == 50 ? 1 : 1000 + i), 0);
  }
  pbl_test_assert_eq(prv_save_avatar(7, 5000), 0);  // a replacement evicts nothing
  for (int i = 0; i < 100; i++) {
    pbl_test_assert(prv_has_avatar(i));
  }
  pbl_test_assert_eq(prv_save_avatar(100, 5001), 0);
  pbl_test_assert(!prv_has_avatar(50));
  pbl_test_assert(prv_has_avatar(100));
  pbl_test_assert_eq(prv_save_avatar(101, 5002), 0);
  pbl_test_assert(!prv_has_avatar(0));  // saved at 1000, now the oldest
  pbl_test_assert(prv_has_avatar(7));
}

static void prv_avatar_file_path(char *path, int i) {
  snprintf(path, 32, "/chatav%02x%02x000000000000", i & 0xff, (i >> 8) & 0xff);
}

// Saved the way chat_db_avatar_write does, without it, so the cache loads them afterwards.
static void prv_put_avatar_file(int i, uint32_t saved, int len) {
  uint8_t key[1 + CHAT_DB_CHAT_KEY_LEN];
  prv_chat_key(key, i);
  pbl_test_assert_eq(chat_db_insert(key, sizeof(key), s_chat, sizeof(s_chat)), 0);
  char path[32];
  prv_avatar_file_path(path, i);
  uint8_t data[8] = {0};
  memcpy(data, &saved, sizeof(saved));
  data[4] = 36;
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_REPLACE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, len), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, data, len), len);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

static void prv_put_avatar_files(void) {
  for (int i = 0; i < 100; i++) {
    prv_put_avatar_file(i, 1000 + i, 8);
  }
}

PBL_TEST(chat_db, avatar_corrupt_file) {
  prv_put_avatar_files();
  prv_put_avatar_file(42, 1042, 2);
  uint8_t key[1 + CHAT_DB_CHAT_KEY_LEN];
  prv_chat_key(key, 42);
  pbl_test_assert_eq(chat_db_avatar_read(&key[1], 36, 0, NULL, 0), -EIO);

  pbl_test_assert_eq(prv_save_avatar(100, 2000), 0);  // the unreadable one goes first
  pbl_test_assert_eq(chat_db_avatar_read(&key[1], 36, 0, NULL, 0), -ENOENT);
  pbl_test_assert(prv_has_avatar(0));
  pbl_test_assert(prv_has_avatar(100));
}

PBL_TEST(chat_db, avatar_header_only_file) {
  prv_put_avatar_files();
  prv_put_avatar_file(42, 1042, 5);  // a header and no picture
  pbl_test_assert_eq(prv_save_avatar(100, 2000), 0);
  pbl_test_assert(!prv_has_avatar(42));
  pbl_test_assert(prv_has_avatar(0));
}

PBL_TEST(chat_db, avatar_busy_file_kept) {
  prv_put_avatar_files();
  char path[32];
  prv_avatar_file_path(path, 0);
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_READ), 0);  // open while the cache loads
  pbl_test_assert_eq(prv_save_avatar(100, 2000), 0);
  prv_avatar_file_path(path, 2);
  struct pbl_fs_file later;
  pbl_test_assert_eq(pbl_fs_open(&later, path, PBL_FS_O_READ), 0);  // opened after it loaded
  pbl_test_assert_eq(prv_save_avatar(101, 2001), 0);
  pbl_test_assert_eq(pbl_fs_close(&later), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  pbl_test_assert(prv_has_avatar(0));
  pbl_test_assert(!prv_has_avatar(1));
  pbl_test_assert(prv_has_avatar(2));
  pbl_test_assert(!prv_has_avatar(3));
  pbl_test_assert(prv_has_avatar(101));
}
