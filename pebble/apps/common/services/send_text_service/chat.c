/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/main.h>
#include <pbl/pp/send.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#include <pebble/services/app_session.h>
#include <pebble/services/chat.h>

PBL_WIRE_CHANNEL_DEFINE(chat_chan);

typedef struct {
  ChatEvent event;
  struct pbl_pp_session *session;
  uint64_t deadline;
  Uuid target;
  int64_t before;
  uint8_t count;
  bool ready;
} Pending;

static PBL_MUTEX_DEFINE(s_lock);
// Reserve the first slot for AppOpened, even while disconnect events await delivery.
static Pending s_pending[7];
static Pending s_launch;
static bool (*s_launcher)(void);
static bool s_active;
static uint16_t s_id;
static struct pbl_pp_session *s_connected;
static void prv_expire(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_timer, prv_expire);

static void prv_lock(void) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
}

static void prv_unlock(void) {
  pbl_mutex_unlock(&s_lock);
}

bool chat_supported(void) {
  struct pbl_pp_capabilities caps;
  app_session_get_system_capabilities(&caps);
  return caps.chat_history_support;
}

bool chat_connected(void) {
  return pbl_pp_session_has_extended_capability(pbl_pp_session_get_system(),
                                                PBL_PP_CAP_CHAT_HISTORY);
}

static void prv_release(Pending *p) {
  pbl_free((void *)p->event.packet.data);
  *p = (Pending){};
}

static void prv_arm(void) {
  uint64_t next = s_launch.deadline;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); i++) {
    uint64_t t = s_pending[i].deadline;
    if (t && (!next || t < next))
      next = t;
  }
  if (next) {
    uint64_t now = pbl_uptime_ms();
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_timer,
                                PBL_MSEC(next > now ? next - now : 1));
  } else {
    pbl_delayed_work_cancel(&s_timer);
  }
}

static void prv_result(struct pbl_pp_session *session, uint16_t id, uint8_t code) {
  uint8_t msg[] = {ChatResult, 1, id & 255, id >> 8, code, 0};
  if (session && session == pbl_pp_session_get_system() && chat_connected()) {
    pbl_pp_send(session, PBL_PP_ENDPOINT_CHAT, msg, sizeof(msg), 0);
  }
}

static void prv_complete(Pending *p, uint8_t status) {
  // A notification can start FindChat before the application finishes launching.
  p->ready = true;
  if (s_active)
    p->deadline = 0;
  p->event.status = status;
  pbl_wire_publish(&chat_chan, nullptr);
}

static void prv_expire(struct pbl_work *work) {
  prv_lock();
  uint64_t now = pbl_uptime_ms();
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); i++) {
    Pending *p = &s_pending[i];
    if (p->deadline && p->deadline <= now) {
      if (!s_active)
        prv_release(p);
      else
        prv_complete(p, p->event.command == ChatSend || p->event.command == ChatAct ? ChatTimeout
                                                                                    : ChatFailed);
    }
  }
  if (s_launch.deadline && s_launch.deadline <= now) {
    prv_result(s_launch.session, s_launch.event.id, ChatUnsupported);
    prv_release(&s_launch);
  }
  prv_arm();
  prv_unlock();
}

static Pending *prv_find(uint16_t id) {
  for (size_t i = id ? 0 : 1; i < PBL_ARRAY_SIZE(s_pending); i++) {
    if (s_pending[i].event.id == id)
      return s_pending + i;
  }
  return nullptr;
}

static int prv_send(const ChatRequest *r, Pending *pending) {
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (!pbl_pp_session_has_extended_capability(session, PBL_PP_CAP_CHAT_HISTORY))
    return -ENOTCONN;
  uint16_t id = 0;
  if (pending) {
    do {
      id = ++s_id;
    } while (!id || prv_find(id));
  }
  uint8_t *buf = pbl_malloc(ChatMaxRequest);
  if (!buf)
    return -ENOMEM;
  size_t len = chat_encode_request(buf, id, r);
  int ret = len ? pbl_pp_send(session, PBL_PP_ENDPOINT_CHAT, buf, len, 0) : -EINVAL;
  pbl_free(buf);
  if (ret || !pending)
    return ret;
  bool slow = r->command == ChatSend || r->command == ChatAppOpened || r->command == ChatFind ||
              r->command == ChatAct;
  *pending = (Pending){
    .event = {.command = r->command, .id = id, .message = r->message},
    .session = session,
    .target = r->target,
    .before = r->time,
    .count = r->count,
    .deadline = pbl_uptime_ms() + (slow ? ChatSendTimeoutMs : 10000),
  };
  prv_arm();
  return id;
}

int chat_request(const ChatRequest *r) {
  prv_lock();
  int ret = -EBUSY;
  if (r->command == ChatNotificationPosted)
    ret = prv_send(r, nullptr);
  else if (s_active) {
    Pending *p = prv_find(0);
    if (p)
      ret = prv_send(r, p);
  }
  prv_unlock();
  return ret;
}

void chat_cancel(uint16_t id) {
  prv_lock();
  Pending *p = prv_find(id);
  if (p)
    prv_release(p);
  prv_arm();
  prv_unlock();
}

bool chat_take(ChatEvent *event) {
  bool found = false;
  prv_lock();
  if (s_launch.event.packet.data) {
    *event = s_launch.event;
    s_launch.event.packet = (ChatBytes){};
    if (!event->id)
      prv_release(&s_launch);
    found = true;
  } else {
    for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); i++) {
      Pending *p = s_pending + i;
      if (p->ready) {
        *event = p->event;
        *p = (Pending){};
        found = true;
        break;
      }
    }
  }
  prv_unlock();
  return found;
}

static void prv_refresh(void) {
  if (!s_active || !chat_connected())
    return;
  Pending *p = &s_pending[0];
  prv_release(p);
  if (prv_send(&(ChatRequest){.command = ChatAppOpened}, p) < 0) {
    do {
      ++s_id;
    } while (!s_id || prv_find(s_id));
    p->event = (ChatEvent){.command = ChatAppOpened, .id = s_id};
    prv_complete(p, ChatFailed);
  }
}

void chat_start(void) {
  prv_lock();
  s_active = true;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); i++) {
    if (s_pending[i].ready)
      s_pending[i].deadline = 0;
  }
  s_connected = chat_connected() ? pbl_pp_session_get_system() : nullptr;
  prv_refresh();
  prv_unlock();
}
void chat_stop(void) {
  prv_lock();
  s_active = false;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); i++)
    prv_release(s_pending + i);
  prv_result(s_launch.session, s_launch.event.id, ChatUnsupported);
  prv_release(&s_launch);
  prv_arm();
  prv_unlock();
}

static void prv_connection(void *closed) {
  prv_lock();
  struct pbl_pp_session *current = chat_connected() ? pbl_pp_session_get_system() : nullptr;
  if (closed && s_connected == closed)
    s_connected = nullptr;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); i++) {
    Pending *p = s_pending + i;
    if (p->session && (p->session == closed || p->session != current)) {
      if (!s_active)
        prv_release(p);
      else if (!p->ready)
        prv_complete(p, ChatDisconnected);
    }
  }
  if (s_launch.session && (s_launch.session == closed || s_launch.session != current))
    prv_release(&s_launch);
  if (s_connected != current) {
    s_connected = current;
    prv_refresh();
  }
  prv_arm();
  prv_unlock();
  pbl_wire_publish(&chat_chan, nullptr);
}

static void prv_session(struct pbl_pp_session *session, enum pbl_pp_session_event event,
                        void *context) {
  if (event == PBL_PP_SESSION_CLOSED || event == PBL_PP_SESSION_CAPABILITIES)
    pbl_pp_main_call(prv_connection, event == PBL_PP_SESSION_CLOSED ? session : nullptr);
}
PBL_PP_SESSION_LISTENER_DEFINE(chat, prv_session, nullptr);

void chat_register_launcher(bool (*launch)(void)) {
  s_launcher = launch;
}

static bool prv_copy(ChatEvent *event, ChatBytes packet) {
  uint8_t *copy = pbl_malloc(packet.size);
  if (!copy)
    return false;
  memcpy(copy, packet.data, packet.size);
  event->packet = (ChatBytes){copy, packet.size};
  return true;
}

static void prv_cancel_find(void) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_pending); ++i) {
    if (s_pending[i].event.command == ChatFind)
      prv_release(s_pending + i);
  }
}

static bool prv_launch(struct pbl_pp_session *session, uint16_t id, ChatBytes packet) {
  if (!s_launcher || s_launch.deadline || !prv_copy(&s_launch.event, packet))
    return false;
  prv_cancel_find();
  s_launch.session = session;
  s_launch.event.id = id;
  s_launch.event.command = ChatOpen;
  s_launch.deadline = pbl_uptime_ms() + 10000;
  if (!s_active && !s_launcher()) {
    prv_release(&s_launch);
    return false;
  }
  prv_arm();
  pbl_wire_publish(&chat_chan, nullptr);
  return true;
}

bool chat_launch_notification(const Uuid *chat, const ChatRequest *find) {
  if (!chat_supported())
    return false;
  prv_lock();
  bool ok = false;
  if (chat)
    ok = prv_launch(nullptr, 0, (ChatBytes){(const uint8_t *)chat, UUID_SIZE});
  else if (find && find->command == ChatFind && s_launcher && !s_launch.deadline) {
    prv_cancel_find();
    Pending *p = prv_find(0);
    ok = p && prv_send(find, p) > 0;
    if (ok && !s_active && !s_launcher()) {
      prv_release(p);
      ok = false;
    }
    prv_arm();
  }
  prv_unlock();
  return ok;
}

void chat_ack_open(uint16_t id, bool shown) {
  prv_lock();
  if (id && s_launch.event.id == id) {
    prv_result(s_launch.session, id, shown ? ChatOk : ChatUnsupported);
    prv_release(&s_launch);
    prv_arm();
  }
  prv_unlock();
}

static bool prv_matches(const Pending *p, const ChatReply *reply) {
  uint8_t cmd = p->event.command;
  if (reply->command == ChatResult)
    return reply->status != ChatOk || cmd == ChatSend || cmd == ChatAppOpened || cmd == ChatAct ||
           cmd == ChatWords;
  if (reply->command == ChatChats)
    return cmd == ChatSearch || (cmd == ChatFind && reply->count == 1);
  if (cmd == ChatGetFullText) {
    ChatBytes rows = reply->rows, key, row;
    ChatRecord view;
    return reply->count == 1 && !reply->more && chat_next_row(&rows, &key, &row) &&
           !memcmp(key.data, &p->event.message, UUID_SIZE) &&
           chat_decode_message(row, &view, true) && view.body.size &&
           !memcmp(view.chat.data, &p->target, UUID_SIZE);
  }
  if (cmd != ChatGifs && (cmd != ChatGetMessages || reply->count > p->count))
    return false;
  ChatBytes rows = reply->rows, key, row;
  for (int i = 0; i < reply->count; i++) {
    ChatRecord view;
    if (!chat_next_row(&rows, &key, &row) || !chat_decode_message(row, &view, false) ||
        memcmp(view.chat.data, &p->target, UUID_SIZE))
      return false;
    if (cmd == ChatGetMessages &&
        (view.time > p->before || (p->before != INT64_MAX && view.time == p->before &&
                                   memcmp(key.data, &p->event.message, UUID_SIZE) >= 0)))
      return false;
  }
  return true;
}

static void prv_receive(struct pbl_pp_session *session, const uint8_t *data, size_t len) {
  if (session != pbl_pp_session_get_system() || !chat_connected())
    return;
  ChatReply reply;
  ChatBytes packet = {data, len};
  if (!chat_decode_reply(packet, &reply)) {
    if (len >= 4 && data[0] == ChatOpen && pbl_get_le16(data + 2))
      prv_result(session, pbl_get_le16(data + 2), ChatUnsupported);
    return;
  }
  prv_lock();
  if (reply.command == ChatOpen) {
    if (!prv_launch(session, reply.id, packet))
      prv_result(session, reply.id, ChatUnsupported);
  } else {
    Pending *p = prv_find(reply.id);
    if (p && !p->ready && p->session == session && prv_matches(p, &reply)) {
      // Words come with the Result.
      bool ok = (reply.command == ChatResult && p->event.command != ChatWords) ||
                prv_copy(&p->event, packet);
      prv_complete(p, ok ? reply.status : ChatFailed);
      prv_arm();
    }
  }
  prv_unlock();
}
PBL_PP_ENDPOINT_DEFINE_MAIN(PBL_PP_ENDPOINT_CHAT, prv_receive);
