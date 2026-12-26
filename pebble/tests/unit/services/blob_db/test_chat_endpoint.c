/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/malloc.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/main.h>
#include <pbl/pp/transport.h>
#include <pbl/util/byteorder.h>

#include <fake_session.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/services/app_session.h>
#include <pebble/services/chat.h>

extern const struct pbl_pp_endpoint pbl_pp_endpoint_0x0037;
static struct fake_transport *s_phone;
static struct pbl_work *s_work;
static uint64_t s_now;

void pbl_pp_main_call(void (*fn)(void *), void *data) {
  fn(data);
}
uint64_t pbl_uptime_ms(void) {
  return s_now;
}
bool pbl_delayed_work_reschedule(struct pbl_workq *q, struct pbl_delayed_work *work,
                                 pbl_timeout_t delay) {
  s_work = &work->work;
  return true;
}

PBL_TEST_SETUP(chat_endpoint) {
  fake_comm_session_init();
  s_phone = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  fake_transport_set_connected(s_phone, true);
  pbl_pp_session_set_capabilities(pbl_pp_session_get_system(), PBL_PP_CAP_CHAT_HISTORY);
  s_now = 0;
  chat_start();
  fake_comm_session_process_send_next();
}
PBL_TEST_TEARDOWN(chat_endpoint) {
  chat_register_launcher(nullptr);
  chat_stop();
  fake_comm_session_cleanup();
}

PBL_TEST(chat_endpoint, timeout) {
  int id = chat_request(&(ChatRequest){.command = ChatSend, .body = "hello"});
  pbl_test_assert(id > 0);
  fake_comm_session_process_send_next();
  ChatEvent event;
  s_now = 39999;
  s_work->fn(s_work);
  pbl_test_assert(!chat_take(&event));
  s_now++;
  s_work->fn(s_work);
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.command, ChatAppOpened);
  pbl_test_assert_eq(event.status, ChatFailed);
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.id, id);
  pbl_test_assert_eq(event.status, ChatTimeout);
  pbl_test_assert(!chat_take(&event));
}

PBL_TEST(chat_endpoint, matching) {
  int id = chat_request(&(ChatRequest){.command = ChatSearch, .title = "test"});
  pbl_test_assert(id > 0);
  fake_comm_session_process_send_next();
  uint8_t msg[] = {ChatMessages, 1, 0, 0, 0, 0, 0};
  pbl_put_le16(id, msg + 2);
  ChatEvent event;
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), msg, sizeof(msg));
  pbl_test_assert(!chat_take(&event));
  msg[0] = ChatResult;
  msg[4] = ChatPermission;
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), msg, sizeof(msg));
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.status, ChatPermission);
  pbl_test_assert_eq(event.id, id);
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), msg, sizeof(msg));
  pbl_test_assert(!chat_take(&event));
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_pp_session_listener, pp_listeners);

static void prv_notify(struct pbl_pp_session *session, enum pbl_pp_session_event event) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_pp_session_listener, pp_listeners, l) {
    l->callback(session, event, l->user_data);
  }
}

PBL_TEST(chat_endpoint, disconnect_does_not_retry_send) {
  int id = chat_request(&(ChatRequest){.command = ChatSend, .body = "hello"});
  pbl_test_assert(id > 0);
  fake_comm_session_process_send_next();
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  fake_transport_set_connected(s_phone, false);
  prv_notify(session, PBL_PP_SESSION_CLOSED);
  ChatEvent event;
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.command, ChatAppOpened);
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.id, id);
  pbl_test_assert_eq(event.status, ChatDisconnected);
  pbl_test_assert(!chat_connected());
  pbl_test_assert(chat_request(&(ChatRequest){.command = ChatSend, .body = "hi"}) < 0);

  session = fake_transport_set_connected(s_phone, true);
  pbl_pp_session_set_capabilities(session, PBL_PP_CAP_CHAT_HISTORY);
  prv_notify(session, PBL_PP_SESSION_CAPABILITIES);
  prv_notify(session, PBL_PP_SESSION_CAPABILITIES);
  fake_comm_session_process_send_next();
  s_now = 40000;
  s_work->fn(s_work);
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.command, ChatAppOpened);
  pbl_test_assert(!chat_take(&event));
}

PBL_TEST(chat_endpoint, exclusive_page_cursor) {
  ChatRequest req = {.command = ChatGetMessages, .count = 1, .time = 10, .message.byte0 = 5};
  int id = chat_request(&req);
  pbl_test_assert(id > 0);
  fake_comm_session_process_send_next();
  uint8_t page[6 + 2 + 16 + 31 + 1] = {ChatMessages, 1,         0,        0,        0, 1, 47, 0, 5,
                                       [24] = 1,     [41] = 10, [50] = 1, ChatBody, 1, 0, 'a'};
  pbl_put_le16(id, page + 2);
  ChatEvent event;
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  pbl_pp_endpoint_0x0037.handler(session, page, sizeof(page));
  pbl_test_assert(!chat_take(&event));
  page[8] = 4;
  page[25] = 1;
  pbl_pp_endpoint_0x0037.handler(session, page, sizeof(page));
  pbl_test_assert(!chat_take(&event));
  page[25] = 0;
  pbl_pp_endpoint_0x0037.handler(session, page, sizeof(page));
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.id, id);
  pbl_test_assert_eq(event.status, ChatOk);
  pbl_free((void *)event.packet.data);
}

PBL_TEST(chat_endpoint, full_text_belongs_to_message_and_chat) {
  ChatRequest req = {.command = ChatGetFullText, .target.byte0 = 7, .message.byte0 = 5};
  int id = chat_request(&req);
  pbl_test_assert(id > 0);
  fake_comm_session_process_send_next();
  uint8_t page[6 + 2 + 16 + 31 + 1] = {ChatMessages, 1,        0,        0, 0, 1,  47, 0, 5,
                                       [24] = 1,     [50] = 1, ChatBody, 1, 0, 'a'};
  pbl_put_le16(id, page + 2);
  ChatEvent event;
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  pbl_pp_endpoint_0x0037.handler(session, page, sizeof(page));
  pbl_test_assert(!chat_take(&event));
  page[25] = 7;
  page[8] = 9;
  pbl_pp_endpoint_0x0037.handler(session, page, sizeof(page));
  pbl_test_assert(!chat_take(&event));
  page[8] = 5;
  pbl_pp_endpoint_0x0037.handler(session, page, sizeof(page));
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.id, id);
  pbl_free((void *)event.packet.data);
}

PBL_TEST(chat_endpoint, reconnect_before_queue_drains) {
  for (int i = 0; i < 6; i++) {
    pbl_test_assert(chat_request(&(ChatRequest){.command = ChatSend, .body = "again"}) > 0);
    fake_comm_session_process_send_next();
  }
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  fake_transport_set_connected(s_phone, false);
  prv_notify(session, PBL_PP_SESSION_CLOSED);
  session = fake_transport_set_connected(s_phone, true);
  pbl_pp_session_set_capabilities(session, PBL_PP_CAP_CHAT_HISTORY);
  prv_notify(session, PBL_PP_SESSION_CAPABILITIES);
  fake_comm_session_process_send_next();
  ChatEvent event;
  for (int i = 0; i < 6; i++) {
    pbl_test_assert(chat_take(&event));
    pbl_test_assert_eq(event.command, ChatSend);
    pbl_test_assert_eq(event.status, ChatDisconnected);
  }
  s_now = 40000;
  s_work->fn(s_work);
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.command, ChatAppOpened);
  pbl_test_assert(!chat_take(&event));
}

void app_session_get_system_capabilities(struct pbl_pp_capabilities *out) {
  *out = (struct pbl_pp_capabilities){.flags = PBL_PP_CAP_CHAT_HISTORY};
}

static uint16_t s_find_id;

static bool prv_launch(void) {
  return true;
}

static void prv_find_sent(uint16_t endpoint, const uint8_t *data, unsigned len) {
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_CHAT);
  pbl_test_assert(len >= 13);
  pbl_test_assert_eq(data[0], ChatFind);
  s_find_id = pbl_get_le16(data + 2);
}

static void prv_early_find(void) {
  chat_stop();
  chat_register_launcher(prv_launch);
  fake_transport_set_sent_cb(s_phone, prv_find_sent);
  s_find_id = 0;
  ChatRequest find = {
    .command = ChatFind,
    .app_id = "com.apple.MobileSMS",
    .title = "Ada",
    .subtitle = "",
    .body = "Hi"
  };
  pbl_test_assert(chat_launch_notification(nullptr, &find));
  fake_comm_session_process_send_next();
  fake_transport_set_sent_cb(s_phone, nullptr);
  pbl_test_assert(s_find_id);
  uint8_t reply[5 + 2 + 16 + 10 + 1] = {ChatChats, 1, 0, 0, 1, 26,        0, 7, [23] = 1,
                                        1,         2, 0, 0, 1, ChatTitle, 1, 0, 'A'};
  pbl_put_le16(s_find_id, reply + 2);
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), reply, sizeof(reply));
}

PBL_TEST(chat_endpoint, find_before_app_start) {
  prv_early_find();
  chat_start();
  ChatEvent event;
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.command, ChatFind);
  pbl_test_assert_eq(event.id, s_find_id);
  pbl_free((void *)event.packet.data);
}

PBL_TEST(chat_endpoint, abandoned_find_expires) {
  prv_early_find();
  s_now = 40000;
  s_work->fn(s_work);
  chat_start();
  ChatEvent event;
  pbl_test_assert(!chat_take(&event));
}

PBL_TEST(chat_endpoint, act_timeout_and_words) {
  int id = chat_request(&(ChatRequest){.command = ChatAct, .action = ChatArchive});
  pbl_test_assert(id > 0);
  s_now = 39999;
  s_work->fn(s_work);
  ChatEvent event;
  pbl_test_assert(!chat_take(&event));
  s_now++;
  s_work->fn(s_work);
  pbl_test_assert(chat_take(&event));
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.id, id);
  // The phone may have done it.
  pbl_test_assert_eq(event.status, ChatTimeout);

  id = chat_request(&(ChatRequest){.command = ChatWords, .title = "h", .subtitle = "", .body = ""});
  pbl_test_assert(id > 0);
  uint8_t msg[] = {ChatResult, 1, 0, 0, ChatOk, 1, ChatBody, 5, 0, 'h', 'i', '\n', 'h', 'o'};
  pbl_put_le16(id, msg + 2);
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), msg, sizeof(msg));
  pbl_test_assert(chat_take(&event));
  ChatReply reply;
  pbl_test_assert(chat_decode_reply(event.packet, &reply));
  pbl_test_assert_eq(reply.draft.size, 5);
  pbl_free((void *)event.packet.data);
}

PBL_TEST(chat_endpoint, gifs_belong_to_chat) {
  int id = chat_request(&(ChatRequest){.command = ChatGifs, .target.byte0 = 7, .title = ""});
  pbl_test_assert(id > 0);
  uint8_t page[6 + 2 + 16 + 27 + 3 + 6 + 1] = {
    ChatMessages, 1,          0, 0, 0, 1, 52, 0, 5,  [24] = 1, [25] = 8,
    [50] = 1,     ChatPhotos, 6, 0, 1, 4, 90, 0, 60, 0
  };
  pbl_put_le16(id, page + 2);
  ChatEvent event;
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), page, sizeof(page));
  pbl_test_assert(!chat_take(&event));
  page[25] = 7;
  pbl_pp_endpoint_0x0037.handler(pbl_pp_session_get_system(), page, sizeof(page));
  pbl_test_assert(chat_take(&event));
  pbl_test_assert_eq(event.id, id);
  pbl_test_assert_eq(event.status, ChatOk);
  pbl_free((void *)event.packet.data);
}
