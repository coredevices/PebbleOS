/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/byteorder.h>

#include <fake_kernel_services_notifications.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/chat_db.h>

PBL_TEST_SETUP(chat) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
}
PBL_TEST_TEARDOWN(chat) {
}

PBL_TEST(chat, history_empty_requires_all_three_stores) {
  const uint8_t key[16] = {1};
  const uint8_t chat[] = {1, 1, 2, 0, 0, 1, ChatTitle, 1, 0, 'A'};
  const uint8_t network[] = {1, 1, ChatTitle, 1, 0, 'N'};
  const uint8_t message[] = {1, [26] = 1, ChatBody, 1, 0, 'M'};
  pbl_test_assert(chat_db_history_empty());
  pbl_test_assert_eq(chat_db_insert(BlobDBIdChats, key, 16, chat, sizeof(chat)), 0);
  pbl_test_assert(!chat_db_history_empty());
  pbl_test_assert_eq(chat_db_delete(BlobDBIdChats, key, 16), 0);
  pbl_test_assert(chat_db_history_empty());
  pbl_test_assert_eq(chat_db_insert(BlobDBIdChatMessages, key, 16, message, sizeof(message)), 0);
  pbl_test_assert(!chat_db_history_empty());
  pbl_test_assert_eq(chat_db_flush(BlobDBIdChatMessages), 0);
  pbl_test_assert(chat_db_history_empty());
  pbl_test_assert_eq(chat_db_insert(BlobDBIdNetworks, key, 1, network, sizeof(network)), 0);
  pbl_test_assert(!chat_db_history_empty());
  pbl_test_assert_eq(chat_db_delete(BlobDBIdNetworks, key, 1), 0);
  pbl_test_assert(chat_db_history_empty());
}

PBL_TEST(chat, window) {
  uint8_t message[26 + 1 + 3 + 512 + 3 + 64 + 3 + 26] = {1};
  message[26] = 3;
  message[27] = ChatBody;
  pbl_put_le16(512, message + 28);
  memset(message + 30, 'b', 512);
  message[542] = ChatSender;
  message[543] = 64;
  memset(message + 545, 's', 64);
  message[609] = ChatPhotos;
  message[610] = 26;
  message[612] = 5;
  for (int i = 0; i < 5; i++) {
    memcpy(message + 613 + 5 * i, (uint8_t[]){4, 1, 0, 1, 0}, 5);
  }
  uint8_t key[16] = {};
  for (int i = 0; i < 200; i++) {
    key[0] = i;
    message[1] = i / 10;
    pbl_put_le64(i / 2, message + 17);
    pbl_test_assert_eq(chat_db_insert(BlobDBIdChatMessages, key, 16, message, sizeof(message)), 0);
  }
  ChatIndex inbox[20];
  pbl_test_assert_eq(chat_db_inbox(inbox, 20), 0);
  const uint8_t chat[] = {2, 1, 2, 0, 0, 2, 1, 1, 0, 'A', 230, 1, 0, 4, 0xff};
  for (int i = 0; i < 20; i++) {
    key[0] = i;
    pbl_test_assert_eq(chat_db_insert(BlobDBIdChats, key, 16, chat, sizeof(chat)), 0);
    uint8_t network[] = {1, 1, 1, 1, 0, 'N'};
    pbl_test_assert_eq(chat_db_insert(BlobDBIdNetworks, key, 1, network, sizeof(network)), 0);
  }
  pbl_test_assert_eq(chat_db_inbox(inbox, 20), 20);
  pbl_test_assert_eq(inbox[0].id.byte0, 19);
  pbl_test_assert_eq(inbox[0].newest.id.byte0, 199);
  ChatCursor rows[4];
  pbl_test_assert_eq(chat_db_thread(&inbox[0].id, rows, 4), 4);
  pbl_test_assert_eq(rows[1].id.byte0, 198);
  pbl_test_assert_eq(rows[3].id.byte0, 196);
  Uuid *id = &inbox[0].id;
  uint8_t pixels[16] = {1};
  chat_avatar_write(id, 13, pixels, 16);
  pbl_test_assert(chat_avatar_read(id, 14, pixels, 16) < 0);
  pbl_test_assert_eq(chat_avatar_read(id, 13, pixels, 16), 0);
  pbl_test_assert_eq(chat_db_delete(BlobDBIdChats, (uint8_t *)id, 16), 0);
  pbl_test_assert(chat_avatar_read(id, 13, pixels, 16) < 0);
  chat_avatar_write(id, 13, pixels, 16);
  pbl_test_assert(chat_avatar_read(id, 13, pixels, 16) < 0);
}

PBL_TEST(chat, request_limits) {
  char body[617];
  memset(body, 'a', 616);
  body[616] = 0;
  uint8_t buf[656];
  ChatRequest req = {.command = ChatSend, .body = body};
  pbl_test_assert_eq(chat_encode_request(buf, 1, &req), 0);
  body[615] = 0;
  pbl_test_assert_eq(chat_encode_request(buf, 1, &req), 656);
  pbl_test_assert_eq(pbl_get_le16(buf + 39), 615);
  // The quote is dropped if there's no room for it.
  req.reply_to.byte0 = 9;
  pbl_test_assert_eq(chat_encode_request(buf, 1, &req), 656);
  pbl_test_assert_eq(buf[37], 1);
  body[596] = 0;
  pbl_test_assert_eq(chat_encode_request(buf, 1, &req), 656);
  pbl_test_assert_eq(buf[37], 2);
  pbl_test_assert_eq(buf[637], ChatReplyTo);
  pbl_test_assert_eq(buf[640], 9);
  req.reply_to = UUID_INVALID;
  pbl_test_assert(chat_encode_request(buf, 1, &req) > 0);
  pbl_test_assert_eq(buf[37], 1);
  req.reply_to = (Uuid){};
  pbl_test_assert(chat_encode_request(buf, 1, &req) > 0);
  pbl_test_assert_eq(buf[37], 1);
  req = (ChatRequest){.command = ChatNotificationPosted, .app_id = "com.apple.MobileSMS"};
  pbl_test_assert_eq(chat_encode_request(buf, 0, &req), 8 + strlen(req.app_id));
  req.app_id = "com.apple.mail";
  pbl_test_assert_eq(chat_encode_request(buf, 0, &req), 0);
}

PBL_TEST(chat, open_chat) {
  uint8_t buf[22 + 10 + 4 + 513] = {ChatOpen, 1, 1};
  memcpy(buf + 20, (uint8_t[]){10, 0, 1, 2, 2, 0, 0, 1, 1, 1, 0, 'x', 1, 3, 0, 2}, 16);
  memset(buf + 36, 'a', 513);
  ChatReply out;
  for (size_t i = 0; i < sizeof(buf) - 1; i++) {
    pbl_test_assert(!chat_decode_reply((ChatBytes){buf, i}, &out));
  }
  pbl_test_assert(chat_decode_reply((ChatBytes){buf, sizeof(buf) - 1}, &out));
  pbl_test_assert_eq(out.draft.size, 512);
  buf[34]++;
  pbl_test_assert(!chat_decode_reply((ChatBytes){buf, sizeof(buf)}, &out));
}

PBL_TEST(chat, find_truncates_utf8) {
  uint8_t buf[656];
  char body[701];
  for (size_t i = 0; i < 700; i += 2)
    memcpy(body + i, "ä", 2);
  body[700] = 0;
  ChatRequest req = {
    .command = ChatFind,
    .time = 1234,
    .app_id = "com.apple.MobileSMS",
    .title = "a",
    .subtitle = "",
    .body = body
  };
  size_t len = chat_encode_request(buf, 37, &req);
  pbl_test_assert(len == 655 || len == 656);
  pbl_test_assert_eq(buf[len - 1], 0xa4);
  pbl_test_assert_eq(pbl_get_le64(buf + 4), 1234);
}

PBL_TEST(chat, reject_malformed_photos_and_text) {
  ChatRecord view;
  uint8_t record[36] = {1, [26] = 1, ChatPhotos, 6, 0, 1, 4, 1, 0, 1, 0};
  pbl_test_assert(chat_decode_message((ChatBytes){record, sizeof(record)}, &view, false));
  record[31] = 5;
  pbl_test_assert(!chat_decode_message((ChatBytes){record, sizeof(record)}, &view, false));
  record[27] = ChatBody;
  record[28] = 1;
  record[30] = 0xc2;
  pbl_test_assert(!chat_decode_message((ChatBytes){record, sizeof(record)}, &view, false));
}

PBL_TEST(chat, reactions_and_actions) {
  ChatRecord view;
  uint8_t record[38] = {1, [26] = 2, ChatBody, 1,    0,    'a', ChatReactions,
                        4, 0,        0xf0,     0x9f, 0x91, 0x8d};
  pbl_test_assert(chat_decode_message((ChatBytes){record, sizeof(record)}, &view, false));
  pbl_test_assert_eq(view.reactions.size, 4);
  record[37] = 'a';
  pbl_test_assert(!chat_decode_message((ChatBytes){record, sizeof(record)}, &view, false));
  record[37] = 0x8d;
  record[31] = ChatQuote;
  pbl_test_assert(chat_decode_message((ChatBytes){record, sizeof(record)}, &view, false));
  pbl_test_assert_eq(view.quote.size, 4);
  // An unknown action is ignored.
  const uint8_t network[] = {1, 2, ChatTitle, 1, 0, 'N', ChatActions, 4, 0, 3, 1, 5, 200};
  pbl_test_assert(
      chat_decode_record(BlobDBIdNetworks, (ChatBytes){network, sizeof(network)}, &view));
  pbl_test_assert_eq(view.actions, 1 << ChatReact | 1 << ChatSendGif);
}

PBL_TEST(chat, encode_act_words_and_gifs) {
  uint8_t buf[656];
  char body[617];
  memset(body, 'a', 616);
  body[616] = 0;
  ChatRequest act =
      {.command = ChatAct, .action = ChatEdit, .target.byte0 = 7, .message.byte0 = 5, .body = body};
  pbl_test_assert_eq(chat_encode_request(buf, 1, &act), 0);
  body[615] = 0;
  pbl_test_assert_eq(chat_encode_request(buf, 1, &act), 656);
  pbl_test_assert_eq(buf[4], ChatEdit);
  pbl_test_assert_eq(buf[5], 7);
  pbl_test_assert_eq(buf[21], 5);
  pbl_test_assert_eq(buf[37], 1);
  act.body = nullptr;
  pbl_test_assert_eq(chat_encode_request(buf, 1, &act), 38);
  pbl_test_assert_eq(buf[37], 0);

  ChatRequest words = {.command = ChatWords, .title = "he", .subtitle = "", .body = "Oh "};
  const uint8_t expected[] = {ChatWords,    1, 1, 0,        3, ChatTitle, 2,   0,   'h', 'e',
                              ChatSubtitle, 0, 0, ChatBody, 3, 0,         'O', 'h', ' '};
  pbl_test_assert_eq(chat_encode_request(buf, 1, &words), sizeof(expected));
  pbl_test_assert(!memcmp(buf, expected, sizeof(expected)));

  ChatRequest gifs = {.command = ChatGifs, .target.byte0 = 7, .title = ""};
  pbl_test_assert_eq(chat_encode_request(buf, 1, &gifs), 24);
  pbl_test_assert_eq(buf[4], 7);
  pbl_test_assert_eq(buf[20], 1);
}
