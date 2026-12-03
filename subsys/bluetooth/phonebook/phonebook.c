/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "store.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/vcard/vcard.h>

#include <host/ble_br_gap.h>
#include <host/ble_br_pbap_pce.h>
#include <host/ble_hs.h>
#include <nimble/nimble_port.h>
#include <syscfg/syscfg.h>

PBL_LOG_MODULE_DEFINE(bt_phonebook, CONFIG_BT_PHONEBOOK_LOG_LEVEL);

static_assert(PBL_BT_PHONEBOOK_NAME_MAX == STORE_NAME_MAX, "name length");

/* The phone book of the peer, and the contacts in it */
#define PHONE_BOOK     "telecom/pb.vcf"
#define PHONE_BOOK_DIR "telecom/pb"
/* What is asked of each contact: little more than what is kept */
#define PHONE_BOOK_FILTER                                                                  \
  (BLE_BR_PBAP_PCE_FILTER_VERSION | BLE_BR_PBAP_PCE_FILTER_FN | BLE_BR_PBAP_PCE_FILTER_N | \
   BLE_BR_PBAP_PCE_FILTER_TEL)
/* Longest number looked up */
#define NUMBER_MAX 32U

#define DIGEST_BASIS 2166136261U
#define DIGEST_PRIME 16777619U

/* A peer that refuses the phone book is asked again a few times, later and later */
#define RETRY_ATTEMPTS     5U
#define RETRY_DELAY_MS     2000U
#define RETRY_DELAY_MAX_MS 30000U

/* As many links as the host takes */
#define LINKS MYNEWT_VAL(BLE_BREDR_MAX_CONNECTIONS)

#define SPACES " \t\r\n"

enum op {
  OP_NONE,
  OP_ENTRIES,
  OP_LOOKUP,
  /* A sync got to its end, and its copy is being ended */
  OP_STORE,
  /*
   * The steps of a sync the peer takes part in: how many contacts it has, whether they are the
   * ones kept if it is to tell, then all of them
   */
  OP_SIZE,
  OP_CHECK,
  OP_SYNC,
};

/* What is wanted of the phone book of the peer, which does one thing at a time */
struct requests {
  /* A number to find the contact of, the peer whose contact it is if it is that of one */
  char number[NUMBER_MAX + 1U];
  uint8_t number_peer[STORE_ADDR_LEN];
  bool number_of_peer;
  /* A phone book to count the entries of */
  char book[BLE_BR_PBAP_PCE_NAME_MAX_LEN + 1];
  /* A sync, and whether it is to copy the contacts even if they look the same */
  bool sync;
  bool forced;
};

/*
 * What the store is to do with the copy of a sync. It writes to flash, so it does on the work
 * queue, a piece at a time: the peer is only asked for the next once the last one is written.
 */
struct store_job {
  bool begin;
  bool data;
  bool end;
  /* Whether the copy that ends came whole */
  bool whole;
  uint16_t handle;
  uint16_t size;
  uint16_t len;
  uint32_t digest;
  uint8_t peer[STORE_ADDR_LEN];
};

/* How the store ended a copy */
struct store_done {
  int ret;
  struct pbl_bt_phonebook__sync_result result;
};

static pbl_bt_phonebook_event_fn *s_fn;
static void *s_arg;
static struct pbl_bt_phonebook_listener *s_listeners;

/* An encrypted link, which the phone book of its peer can be connected over */
struct link {
  /* BLE_HS_CONN_HANDLE_NONE if the entry is free */
  uint16_t handle;
  uint8_t addr[STORE_ADDR_LEN];
};

static atomic_uint_fast16_t s_handle = BLE_HS_CONN_HANDLE_NONE;
static struct pbl_bt_link_listener s_link_listener;
static struct link s_links[LINKS];
/* The link whose peer is served, and whether its phone book is being connected */
static uint16_t s_link_handle = BLE_HS_CONN_HANDLE_NONE;
static uint8_t s_peer[STORE_ADDR_LEN];
static bool s_connecting;
/* Attempts made after a refusal, and whether the wait for the next is one to act on */
static uint8_t s_retries;
static bool s_retry_waiting;
static struct pbl_delayed_work s_retry_work;
/* The link is kept out of sniff mode for a request under way */
static bool s_busy;
static atomic_bool s_paused;
/* Asked for from any thread, and done on the host thread, as is all that follows */
static PBL_MUTEX_DEFINE(s_requests_lock);
static struct requests s_requests;
static struct ble_npl_event s_requests_event;
static enum op s_op;
static bool s_sync_forced;
/* The sync under way was stopped, to be done again once syncs go on */
static bool s_sync_stopped;
/* Of the contacts being read, and how many the peer said it has */
static uint32_t s_digest;
static uint16_t s_size;
/* Set on the host thread, taken on the work queue */
static PBL_MUTEX_DEFINE(s_store_lock);
static struct store_job s_store_job;
static uint8_t s_store_piece[MYNEWT_VAL(BLE_BREDR_OBEX_MAX_PKT_LEN)];
static struct pbl_work s_store_work;
/* The peer of the copy, whether it was removed meanwhile, and how the sync that ended went */
static uint8_t s_store_peer[STORE_ADDR_LEN];
static bool s_store_cleared;
static int s_store_status;
/* The sync that ended is to be done again once syncs go on */
static bool s_store_put_off;
/* When the download of a sync started */
static uint64_t s_sync_start_ms;
/* The number the peer is asked about, and the peer it is of, if it is of one */
static char s_number[NUMBER_MAX + 1U];
static uint8_t s_number_peer[STORE_ADDR_LEN];
static bool s_number_of_peer;
/* The first entry of its listing, from after the name of its element as far as there is room */
static const char s_card[] = "<card";
static size_t s_card_matched;
static char s_listing[192];
static size_t s_listing_len;

static void prv_emit(const struct pbl_bt_phonebook_event *event) {
  if (s_fn != nullptr) {
    s_fn(event, s_arg);
  }
  for (struct pbl_bt_phonebook_listener *l = s_listeners; l != nullptr; l = l->next) {
    l->fn(event, l->arg);
  }
}

static void prv_emit_lookup(int status, const char *number, const char *name,
                            enum pbl_bt_phonebook_origin origin) {
  const struct pbl_bt_phonebook_event event = {
    .type = PBL_BT_PHONEBOOK_EVENT_LOOKUP,
    .lookup = {
      .status = status,
      .addr = s_number_of_peer ? s_number_peer : nullptr,
      .number = number,
      .name = name,
      .origin = origin,
    },
  };

  prv_emit(&event);
}

static void prv_emit_entries(int status, uint16_t count) {
  const struct pbl_bt_phonebook_event event = {
    .type = PBL_BT_PHONEBOOK_EVENT_ENTRIES,
    .entries = {.status = status, .count = count},
  };

  prv_emit(&event);
}

/* The numbers of the copy of the peer that is served, or of the newest copy without one */
static unsigned int prv_count(void) {
  return pbl_bt_phonebook__store_count(s_link_handle != BLE_HS_CONN_HANDLE_NONE ? s_peer : nullptr);
}

/* A sync that ended before any of it was stored */
static void prv_emit_sync_failed(int status) {
  const struct pbl_bt_phonebook_event event = {
    .type = PBL_BT_PHONEBOOK_EVENT_SYNC_DONE,
    .sync = {.status = status, .numbers = prv_count()},
  };

  PBL_LOG_DBG("Sync failed (%d)", status);
  prv_emit(&event);
}

/* Asks the peer who has a number: the answer is a listing with the contacts that match. */
static int prv_lookup_remote(const char *number) {
  const struct ble_br_pbap_pce_listing_params params = {
    .search_attr = BLE_BR_PBAP_PCE_SEARCH_NUMBER,
    .search_value = number,
    .max_list_count = 1U,
  };

  s_card_matched = 0U;
  s_listing_len = 0U;

  return ble_br_pbap_pce_pull_vcard_listing(s_handle, PHONE_BOOK_DIR, &params);
}

/* Asks the peer how many entries a phone book has, by asking for none of them. */
static int prv_size(const char *book) {
  const struct ble_br_pbap_pce_pull_params params = {0};

  return ble_br_pbap_pce_pull_phonebook(s_handle, book, &params);
}

/* The digest of what the peer sends, FNV-1a: enough to tell that nothing changed. */
static void prv_digest(const uint8_t *data, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    s_digest = (s_digest ^ data[i]) * DIGEST_PRIME;
  }
}

static int prv_pull(void) {
  const struct ble_br_pbap_pce_pull_params params = {
    .filter = PHONE_BOOK_FILTER,
    .format = BLE_BR_PBAP_PCE_FORMAT_VCARD30,
    .max_list_count = BLE_BR_PBAP_PCE_LIST_COUNT_ALL,
  };

  s_digest = DIGEST_BASIS;

  return ble_br_pbap_pce_pull_phonebook(s_handle, PHONE_BOOK, &params);
}

/*
 * Reads the contacts of the peer, which has as many as the ones kept, to tell whether they are
 * the same: they are only copied again if they are not.
 */
static void prv_check(uint16_t size) {
  const int rc = prv_pull();

  if (rc != 0) {
    prv_emit_sync_failed(rc);
    return;
  }

  s_size = size;
  s_op = OP_CHECK;
}

/* Copies the contacts of the peer, which had that many when asked. */
static void prv_sync(uint16_t size) {
  int rc;

  s_sync_start_ms = pbl_uptime_ms();
  rc = prv_pull();
  if (rc != 0) {
    prv_emit_sync_failed(rc);
    return;
  }

  s_op = OP_SYNC;
  memcpy(s_store_peer, s_peer, sizeof(s_store_peer));
  s_store_cleared = false;
  pbl_mutex_lock(&s_store_lock, PBL_FOREVER);
  s_store_job.begin = true;
  s_store_job.size = size;
  memcpy(s_store_job.peer, s_peer, sizeof(s_store_job.peer));
  pbl_mutex_unlock(&s_store_lock);
  (void)pbl_work_submit(&pbl_sys_workq, &s_store_work);
}

/* Hands a piece of the phone book to the store. Returns whether it took it. */
static bool prv_store_data(uint16_t handle, const uint8_t *data, size_t len) {
  bool taken;

  pbl_mutex_lock(&s_store_lock, PBL_FOREVER);
  /* A peer that does not wait to be asked for the next piece */
  taken = !s_store_job.data && len <= sizeof(s_store_piece);
  if (taken) {
    memcpy(s_store_piece, data, len);
    s_store_job.data = true;
    s_store_job.handle = handle;
    s_store_job.len = (uint16_t)len;
  }
  pbl_mutex_unlock(&s_store_lock);
  if (taken) {
    (void)pbl_work_submit(&pbl_sys_workq, &s_store_work);
  }

  return taken;
}

/* The sync is over for the peer: what it tells waits for the store to end the copy. */
static void prv_store_end(int status, bool put_off) {
  if (s_store_cleared && status == 0) {
    status = BLE_HS_EPREEMPTED;
  }
  s_store_status = status;
  s_store_put_off = put_off;
  s_op = OP_STORE;
  pbl_mutex_lock(&s_store_lock, PBL_FOREVER);
  s_store_job.end = true;
  s_store_job.whole = status == 0;
  s_store_job.digest = s_digest;
  pbl_mutex_unlock(&s_store_lock);
  (void)pbl_work_submit(&pbl_sys_workq, &s_store_work);
}

/* Keeps the link of the peer active while it is asked something. */
static void prv_busy_update(void) {
  const bool busy = s_handle != BLE_HS_CONN_HANDLE_NONE && s_op != OP_NONE;

  if (busy == s_busy) {
    return;
  }

  s_busy = busy;
  pbl_bt_link_set_busy(s_peer, busy);
}

/* Runs on the host thread: starts what is wanted next, if the phone book is done with the last. */
static void prv_requests_next(void) {
  struct requests requests;
  char name[STORE_NAME_MAX + 1U];
  const bool connected = s_handle != BLE_HS_CONN_HANDLE_NONE;
  int rc;

  /* A sync under way is stopped while they are held back */
  if (connected && s_op >= OP_SIZE && !s_sync_stopped && atomic_load(&s_paused)) {
    s_sync_stopped = ble_br_pbap_pce_abort(s_handle) == 0;
  }

  while (s_op == OP_NONE) {
    /* A number goes first, a sync last, and not while they are held back */
    pbl_mutex_lock(&s_requests_lock, PBL_FOREVER);
    requests = s_requests;
    if (requests.number[0] != '\0') {
      s_requests.number[0] = '\0';
    } else if (requests.book[0] != '\0') {
      s_requests.book[0] = '\0';
    } else if (requests.sync && (!connected || !atomic_load(&s_paused))) {
      s_requests.sync = false;
      s_requests.forced = false;
    } else {
      requests.sync = false;
    }
    pbl_mutex_unlock(&s_requests_lock);

    if (requests.number[0] != '\0') {
      const uint8_t *peer = requests.number_of_peer ? requests.number_peer : nullptr;

      strcpy(s_number, requests.number);
      memcpy(s_number_peer, requests.number_peer, sizeof(s_number_peer));
      s_number_of_peer = requests.number_of_peer;
      /* A sync may have brought it since it was asked for. Only its own peer is asked */
      if (pbl_bt_phonebook__store_lookup(peer, s_number, name) == 0) {
        prv_emit_lookup(0, s_number, name, PBL_BT_PHONEBOOK_ORIGIN_LOCAL);
      } else if (connected && (peer == nullptr || memcmp(peer, s_peer, sizeof(s_peer)) == 0) &&
                 prv_lookup_remote(s_number) == 0) {
        s_op = OP_LOOKUP;
      } else {
        prv_emit_lookup(0, s_number, nullptr, PBL_BT_PHONEBOOK_ORIGIN_LOCAL);
      }
    } else if (requests.book[0] != '\0') {
      rc = connected ? prv_size(requests.book) : BLE_HS_ENOTCONN;
      if (rc == 0) {
        s_op = OP_ENTRIES;
      } else {
        prv_emit_entries(rc, 0U);
      }
    } else if (requests.sync) {
      /* One the connection asks for is asked again by the next */
      rc = connected ? prv_size(PHONE_BOOK) : BLE_HS_ENOTCONN;
      if (rc == 0) {
        s_sync_forced = requests.forced;
        s_op = OP_SIZE;
      } else if (connected || requests.forced) {
        prv_emit_sync_failed(rc);
      }
    } else {
      break;
    }
  }

  prv_busy_update();
}

static void prv_requests_event(struct ble_npl_event *event) {
  prv_requests_next();
}

/* Has the host thread look at what is wanted, from another thread. */
static void prv_requests_kick(void) {
  ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_requests_event);
}

static void prv_request_sync(bool forced) {
  pbl_mutex_lock(&s_requests_lock, PBL_FOREVER);
  s_requests.sync = true;
  s_requests.forced = s_requests.forced || forced;
  pbl_mutex_unlock(&s_requests_lock);
}

/* Keeps what follows the start of the first entry of the listing, which comes in pieces. */
static void prv_listing_data(const uint8_t *data, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    const char c = (char)data[i];

    if (s_card_matched < strlen(s_card)) {
      if (c == s_card[s_card_matched]) {
        s_card_matched++;
      } else {
        s_card_matched = c == s_card[0] ? 1U : 0U;
      }
    } else if (s_listing_len == 0U && strchr(SPACES "/>", c) == nullptr) {
      /* Another element, whose name only starts the same */
      s_card_matched = 0U;
    } else if (s_listing_len < sizeof(s_listing) - 1U) {
      s_listing[s_listing_len++] = c;
    }
  }
}

/*
 * The value of the name attribute of an element, from after the name of the element: it ends
 * where its quote does, or where what was kept of the element does.
 */
static char *prv_attribute_name(char *c) {
  if (strchr(SPACES, *c) == nullptr) {
    return nullptr;
  }

  while (true) {
    const char *attribute;
    size_t attribute_len;
    char quote[2] = {0};
    char *value;

    c += strspn(c, SPACES);
    attribute = c;
    attribute_len = strcspn(c, SPACES "=/>");
    c += attribute_len;
    c += strspn(c, SPACES);
    if (attribute_len == 0U || *c != '=') {
      return nullptr;
    }
    c++;
    c += strspn(c, SPACES);
    quote[0] = *c;
    if (quote[0] != '"' && quote[0] != '\'') {
      return nullptr;
    }

    value = ++c;
    c += strcspn(c, quote);
    if (attribute_len == strlen("name") && memcmp(attribute, "name", attribute_len) == 0) {
      *c = '\0';
      return value;
    }
    if (*c == '\0') {
      return nullptr;
    }
    c++;
  }
}

/* Undoes the entities of a text, in place. One the end of the text cuts is left out. */
static void prv_unescape(char *text) {
  static const struct {
    const char *entity;
    char c;
  } entities[] = {
    {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''},
  };
  char *out = text;

  while (*text != '\0') {
    const size_t left = strlen(text);
    char c = *text;
    size_t len = 1U;

    for (size_t i = 0U; c == '&' && i < PBL_ARRAY_SIZE(entities); i++) {
      const size_t entity_len = strlen(entities[i].entity);

      if (strncmp(text, entities[i].entity, PBL_MIN(left, entity_len)) != 0) {
        continue;
      }
      if (left < entity_len) {
        *out = '\0';
        return;
      }
      c = entities[i].c;
      len = entity_len;
      break;
    }

    *out++ = c;
    text += len;
  }
  *out = '\0';
}

/*
 * The name of the first entry of a listing, <card handle="1.vcf" name="Last;First"/>: peers
 * differ on the spaces and on the quotes, and may leave the name out.
 */
static void prv_listing_done(void) {
  char name[STORE_NAME_MAX + 1U];
  char *parts;

  s_listing[s_listing_len] = '\0';
  parts = prv_attribute_name(s_listing);
  if (parts != nullptr) {
    prv_unescape(parts);
  }
  if (parts == nullptr || pbl_vcard_name_from_parts(parts, name) == 0U) {
    prv_emit_lookup(0, s_number, nullptr, PBL_BT_PHONEBOOK_ORIGIN_REMOTE);
    return;
  }

  prv_emit_lookup(0, s_number, name, PBL_BT_PHONEBOOK_ORIGIN_REMOTE);
}

/* The peer said how many contacts it has: they are copied if the ones kept are not those. */
static void prv_size_done(const struct ble_br_pbap_pce_event *event) {
  struct pbl_bt_phonebook_event up_to_date = {.type = PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE};
  uint16_t size = 0U;

  if (event->complete.status != 0) {
    prv_emit_sync_failed(event->complete.status);
    return;
  }

  if ((event->complete.flags & BLE_BR_PBAP_PCE_COMPLETE_F_PHONEBOOK_SIZE) != 0U) {
    size = event->complete.phonebook_size;
  }
  if (!pbl_bt_phonebook__store_synced(s_peer, size)) {
    prv_sync(size);
  } else if (s_sync_forced) {
    prv_check(size);
  } else {
    up_to_date.up_to_date.numbers = prv_count();
    prv_emit(&up_to_date);
  }
}

/* The contacts of the peer were read: they are copied if they are not the ones kept. */
static void prv_check_done(int status) {
  struct pbl_bt_phonebook_event up_to_date = {.type = PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE};

  if (status != 0) {
    prv_emit_sync_failed(status);
    return;
  }

  if (pbl_bt_phonebook__store_same(s_peer, s_size, s_digest)) {
    up_to_date.up_to_date.numbers = prv_count();
    prv_emit(&up_to_date);
    return;
  }

  prv_sync(s_size);
}

static void prv_sync_done(int status, const struct store_done *done) {
  struct pbl_bt_phonebook_event event = {
    .type = PBL_BT_PHONEBOOK_EVENT_SYNC_DONE,
    .sync = {
      .status = status != 0 ? status : done->ret,
      .contacts = done->result.contacts,
      .numbers = done->result.numbers,
      .left_out = done->result.left_out,
      .duration_ms = (uint32_t)(pbl_uptime_ms() - s_sync_start_ms),
    },
  };

  /* The copy there was stays */
  if (event.sync.status != 0) {
    event.sync.numbers = prv_count();
  }
  PBL_LOG_DBG("Sync done (%d): %u numbers", event.sync.status, event.sync.numbers);
  prv_emit(&event);
}

/* A sync ended while syncs are held back: it is done again once they go on, and tells then. */
static void prv_sync_put_off(void) {
  PBL_LOG_DBG("Sync put off");
  prv_request_sync(s_sync_forced);
}

/* Runs on the host thread: the store ended the copy of the sync. */
static int prv_store_done_call(void *arg) {
  s_op = OP_NONE;
  if (s_store_put_off) {
    prv_sync_put_off();
  } else {
    prv_sync_done(s_store_status, arg);
  }
  prv_requests_next();

  return 0;
}

/* Runs on the host thread: there is no storage for the copy, so the peer need not send it. */
static int prv_store_failed_call(void *arg) {
  if (s_op == OP_SYNC && s_handle != BLE_HS_CONN_HANDLE_NONE) {
    (void)ble_br_pbap_pce_abort(s_handle);
  }

  return 0;
}

static void prv_store_work(struct pbl_work *work) {
  struct store_done done = {0};
  struct store_job job;
  int ret;

  pbl_mutex_lock(&s_store_lock, PBL_FOREVER);
  job = s_store_job;
  s_store_job.begin = false;
  s_store_job.end = false;
  pbl_mutex_unlock(&s_store_lock);

  if (job.begin) {
    ret = pbl_bt_phonebook__store_sync_begin(job.peer, job.size);
    if (ret != 0) {
      /* The end of the request ends the sync, as failed */
      PBL_LOG_ERR("No storage for the copy (%d)", ret);
      (void)ble_br_gap_call(prv_store_failed_call, nullptr);
    }
  }
  if (job.data) {
    pbl_bt_phonebook__store_sync_data(s_store_piece, job.len);
    pbl_mutex_lock(&s_store_lock, PBL_FOREVER);
    s_store_job.data = false;
    pbl_mutex_unlock(&s_store_lock);
    (void)ble_br_pbap_pce_next(job.handle);
  }
  if (job.end) {
    done.ret = pbl_bt_phonebook__store_sync_end(job.whole, job.digest, &done.result);
    (void)ble_br_gap_call(prv_store_done_call, &done);
  }
}

static void prv_retry_later(void);

/* The peer may ask its user to allow it the first time. */
static void prv_connect(void) {
  struct pbl_bt_phonebook_event out = {.type = PBL_BT_PHONEBOOK_EVENT_CONNECTED};

  if (s_link_handle == BLE_HS_CONN_HANDLE_NONE || s_connecting ||
      s_handle != BLE_HS_CONN_HANDLE_NONE) {
    return;
  }

  out.connected.status = ble_br_pbap_pce_connect(s_link_handle);
  if (out.connected.status != 0) {
    prv_emit(&out);
    prv_retry_later();
    return;
  }

  s_connecting = true;
}

static int prv_retry_call(void *arg) {
  /* A timeout that was on its way when the wait was given up is not one to act on */
  if (s_retry_waiting) {
    s_retry_waiting = false;
    prv_connect();
  }

  return 0;
}

static void prv_retry_timeout(struct pbl_work *work) {
  (void)ble_br_gap_call(prv_retry_call, nullptr);
}

/* The peer refused, as while its user has not allowed it yet: again after a while. */
static void prv_retry_later(void) {
  const uint32_t delay_ms = PBL_MIN(RETRY_DELAY_MS << s_retries, RETRY_DELAY_MAX_MS);

  if (s_retries == RETRY_ATTEMPTS) {
    return;
  }

  s_retries++;
  s_retry_waiting = true;
  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &s_retry_work, PBL_MSEC(delay_ms));
}

static void prv_retry_stop(void) {
  s_retries = 0U;
  s_retry_waiting = false;
  (void)pbl_delayed_work_cancel(&s_retry_work);
}

/* Runs on the host thread. */
static void prv_pbap_event(const struct ble_br_pbap_pce_event *event, void *arg) {
  struct pbl_bt_phonebook_event out = {0};
  enum op op;
  bool held;

  switch (event->type) {
    case BLE_BR_PBAP_PCE_EVENT_CONNECT:
      s_connecting = false;
      out.type = PBL_BT_PHONEBOOK_EVENT_CONNECTED;
      out.connected.status = event->connect.status;
      if (event->connect.status != 0) {
        PBL_LOG_DBG("No access to the phone book (%d)", event->connect.status);
        prv_emit(&out);
        prv_retry_later();
        break;
      }
      prv_retry_stop();
      s_handle = event->conn_handle;
      /* The pieces of a sync are written before the next is asked for */
      if (ble_br_pbap_pce_set_flow_control(event->conn_handle, true) != 0) {
        PBL_LOG_ERR("Could not pace the phone book");
      }
      out.connected.l2cap = event->connect.transport == BLE_BR_PBAP_PCE_TRANSPORT_L2CAP;
      PBL_LOG_DBG("Connected");
      prv_emit(&out);
      /* The contacts are copied if they changed, or if there is no copy of them */
      prv_request_sync(false);
      prv_requests_next();
      break;
    case BLE_BR_PBAP_PCE_EVENT_DISCONNECT:
      s_handle = BLE_HS_CONN_HANDLE_NONE;
      op = s_op;
      s_op = OP_NONE;
      held = s_sync_stopped || atomic_load(&s_paused);
      s_sync_stopped = false;
      if (op == OP_STORE) {
        s_op = OP_STORE;
      } else if (op == OP_SYNC) {
        prv_store_end(BLE_HS_ENOTCONN, held);
      } else if (op >= OP_SIZE && held) {
        prv_sync_put_off();
      } else if (op == OP_SIZE || op == OP_CHECK) {
        prv_emit_sync_failed(BLE_HS_ENOTCONN);
      } else if (op == OP_LOOKUP) {
        prv_emit_lookup(BLE_HS_ENOTCONN, s_number, nullptr, PBL_BT_PHONEBOOK_ORIGIN_REMOTE);
      } else if (op == OP_ENTRIES) {
        prv_emit_entries(BLE_HS_ENOTCONN, 0U);
      }
      PBL_LOG_DBG("Disconnected");
      out.type = PBL_BT_PHONEBOOK_EVENT_DISCONNECTED;
      prv_emit(&out);
      /* What was still wanted of the peer ends here */
      prv_requests_next();
      /* Another peer was waiting for this one to go */
      if (event->conn_handle != s_link_handle) {
        prv_connect();
      }
      break;
    case BLE_BR_PBAP_PCE_EVENT_DATA:
      if (s_op == OP_LOOKUP) {
        prv_listing_data(event->data.data, event->data.len);
      } else if (s_op == OP_CHECK) {
        prv_digest(event->data.data, event->data.len);
      } else if (s_op == OP_SYNC) {
        prv_digest(event->data.data, event->data.len);
        /* The store asks for the next piece */
        if (prv_store_data(event->conn_handle, event->data.data, event->data.len)) {
          break;
        }
        (void)ble_br_pbap_pce_abort(event->conn_handle);
      }
      (void)ble_br_pbap_pce_next(event->conn_handle);
      break;
    case BLE_BR_PBAP_PCE_EVENT_COMPLETE:
      op = s_op;
      s_op = OP_NONE;
      held = s_sync_stopped || atomic_load(&s_paused);
      s_sync_stopped = false;
      if (op == OP_SYNC) {
        /* A sync that got to its end all the same is kept */
        prv_store_end(event->complete.status, held && event->complete.status != 0);
      } else if (op >= OP_SIZE && held) {
        prv_sync_put_off();
      } else if (op == OP_SIZE) {
        prv_size_done(event);
      } else if (op == OP_CHECK) {
        prv_check_done(event->complete.status);
      } else if (op == OP_LOOKUP) {
        /* Peers answer a search that matches nothing with an empty listing, or with not found */
        if (event->complete.status == BLE_HS_ENOENT) {
          prv_emit_lookup(0, s_number, nullptr, PBL_BT_PHONEBOOK_ORIGIN_REMOTE);
        } else if (event->complete.status != 0) {
          prv_emit_lookup(event->complete.status, s_number, nullptr,
                          PBL_BT_PHONEBOOK_ORIGIN_REMOTE);
        } else {
          prv_listing_done();
        }
      } else if (op == OP_ENTRIES) {
        if (event->complete.status != 0) {
          prv_emit_entries(event->complete.status, 0U);
        } else if ((event->complete.flags & BLE_BR_PBAP_PCE_COMPLETE_F_PHONEBOOK_SIZE) != 0U) {
          prv_emit_entries(0, event->complete.phonebook_size);
        }
      }
      prv_requests_next();
      break;
    default:
      break;
  }
}

static struct link *prv_link_find(uint16_t handle) {
  for (size_t i = 0U; i < LINKS; i++) {
    if (s_links[i].handle == handle) {
      return &s_links[i];
    }
  }

  return nullptr;
}

/* One peer at a time: the first whose link is encrypted, until that link is gone. */
static void prv_serve(const struct link *link) {
  s_link_handle = link->handle;
  memcpy(s_peer, link->addr, sizeof(s_peer));
  prv_retry_stop();
  prv_connect();
}

/* Runs on the host thread. */
static void prv_link_event(const struct pbl_bt_link_event *event, void *arg) {
  struct link *link = prv_link_find(event->conn_handle);

  switch (event->type) {
    case PBL_BT_LINK_EVENT_ENCRYPTED:
      if (link == nullptr) {
        link = prv_link_find(BLE_HS_CONN_HANDLE_NONE);
        if (link == nullptr) {
          break;
        }
        link->handle = event->conn_handle;
      }
      memcpy(link->addr, event->addr, sizeof(link->addr));
      if (s_link_handle == BLE_HS_CONN_HANDLE_NONE) {
        prv_serve(link);
      } else if (s_link_handle == event->conn_handle) {
        memcpy(s_peer, link->addr, sizeof(s_peer));
        prv_connect();
      }
      break;
    case PBL_BT_LINK_EVENT_SERVICES:
      /* Again, if it was refused before */
      if (event->conn_handle == s_link_handle) {
        prv_connect();
      }
      break;
    case PBL_BT_LINK_EVENT_DOWN:
      if (link != nullptr) {
        link->handle = BLE_HS_CONN_HANDLE_NONE;
      }
      if (event->conn_handle != s_link_handle) {
        break;
      }
      /* The host ends the phone book with the link, which no longer counts as kept active */
      s_link_handle = BLE_HS_CONN_HANDLE_NONE;
      s_connecting = false;
      s_busy = false;
      prv_retry_stop();
      /* A peer that was there meanwhile is served at once */
      for (size_t i = 0U; i < LINKS; i++) {
        if (s_links[i].handle != BLE_HS_CONN_HANDLE_NONE) {
          prv_serve(&s_links[i]);
          break;
        }
      }
      break;
    default:
      break;
  }
}

int pbl_bt_phonebook_init(pbl_bt_phonebook_event_fn *fn, void *arg) {
  int ret;

  s_fn = fn;
  s_arg = arg;
  ble_npl_event_init(&s_requests_event, prv_requests_event, nullptr);
  pbl_delayed_work_init(&s_retry_work, prv_retry_timeout);
  pbl_work_init(&s_store_work, prv_store_work);
  s_store_job = (struct store_job){0};
  for (size_t i = 0U; i < LINKS; i++) {
    s_links[i].handle = BLE_HS_CONN_HANDLE_NONE;
  }
  s_link_handle = BLE_HS_CONN_HANDLE_NONE;
  s_connecting = false;
  s_busy = false;
  s_retries = 0U;
  s_retry_waiting = false;

  if (ble_br_pbap_pce_init(prv_pbap_event, nullptr) != 0) {
    return -EIO;
  }

  if (s_link_listener.fn == nullptr) {
    s_link_listener.fn = prv_link_event;
    pbl_bt_link_listener_register(&s_link_listener);
  }

  ret = pbl_bt_phonebook__store_init();
  if (ret != 0) {
    PBL_LOG_ERR("Could not read the copy (%d)", ret);
  }

  return ret;
}

void pbl_bt_phonebook_listener_register(struct pbl_bt_phonebook_listener *listener) {
  listener->next = s_listeners;
  s_listeners = listener;
}

int pbl_bt_phonebook_disconnect(void) {
  const uint16_t handle = s_handle;

  if (handle == BLE_HS_CONN_HANDLE_NONE) {
    return -ENOTCONN;
  }

  return ble_br_pbap_pce_disconnect(handle) == 0 ? 0 : -EIO;
}

int pbl_bt_phonebook_sync(void) {
  if (s_handle == BLE_HS_CONN_HANDLE_NONE) {
    return -ENOTCONN;
  }

  prv_request_sync(true);
  prv_requests_kick();

  return 0;
}

void pbl_bt_phonebook_pause(bool pause) {
  atomic_store(&s_paused, pause);
  prv_requests_kick();
}

int pbl_bt_phonebook_lookup(const uint8_t *addr, const char *number, char *name, size_t len,
                            bool search) {
  char found[STORE_NAME_MAX + 1U];
  char dialled[2];

  /* Nothing to look for, here or at the peer */
  if (pbl_vcard_number_dialled(number, dialled, sizeof(dialled) - 1U) == 0U) {
    return -ENOENT;
  }

  if (pbl_bt_phonebook__store_lookup(addr, number, found) == 0) {
    if (len > 0U) {
      strncpy(name, found, len - 1U);
      name[len - 1U] = '\0';
    }
    return 0;
  }
  if (!search) {
    return -ENOENT;
  }

  pbl_mutex_lock(&s_requests_lock, PBL_FOREVER);
  strncpy(s_requests.number, number, sizeof(s_requests.number) - 1U);
  s_requests.number[sizeof(s_requests.number) - 1U] = '\0';
  s_requests.number_of_peer = addr != nullptr;
  if (addr != nullptr) {
    memcpy(s_requests.number_peer, addr, sizeof(s_requests.number_peer));
  }
  pbl_mutex_unlock(&s_requests_lock);
  prv_requests_kick();

  return -EINPROGRESS;
}

/* What is being copied of a peer goes with its copy: the sync ends as failed. */
static int prv_clear_call(void *arg) {
  const uint8_t *addr = arg;

  if ((s_op != OP_SYNC && s_op != OP_STORE) ||
      (addr != nullptr && memcmp(addr, s_store_peer, sizeof(s_store_peer)) != 0)) {
    return 0;
  }

  s_store_cleared = true;
  if (s_op == OP_STORE && s_store_status == 0) {
    s_store_status = BLE_HS_EPREEMPTED;
  }
  pbl_mutex_lock(&s_store_lock, PBL_FOREVER);
  s_store_job.whole = false;
  pbl_mutex_unlock(&s_store_lock);
  if (s_op == OP_SYNC && s_handle != BLE_HS_CONN_HANDLE_NONE) {
    (void)ble_br_pbap_pce_abort(s_handle);
  }

  return 0;
}

int pbl_bt_phonebook_clear(const uint8_t *addr) {
  (void)ble_br_gap_call(prv_clear_call, (void *)addr);

  /* Not on the host thread, as it writes to flash */
  return pbl_bt_phonebook__store_clear(addr);
}

int pbl_bt_phonebook_entries(const char *book) {
  if (s_handle == BLE_HS_CONN_HANDLE_NONE) {
    return -ENOTCONN;
  }

  pbl_mutex_lock(&s_requests_lock, PBL_FOREVER);
  snprintf(s_requests.book, sizeof(s_requests.book), "telecom/%.3s.vcf", book);
  pbl_mutex_unlock(&s_requests_lock);
  prv_requests_kick();

  return 0;
}

static int prv_get_status_call(void *arg) {
  struct pbl_bt_phonebook_status *status = arg;

  *status = (struct pbl_bt_phonebook_status){
    .connected = s_handle != BLE_HS_CONN_HANDLE_NONE,
    .syncing = s_op == OP_SYNC || s_op == OP_STORE,
    .paused = atomic_load(&s_paused),
    .numbers = prv_count(),
  };
  if (s_link_handle != BLE_HS_CONN_HANDLE_NONE) {
    status->peer = true;
    memcpy(status->addr, s_peer, sizeof(status->addr));
  }

  return 0;
}

void pbl_bt_phonebook_get_status(struct pbl_bt_phonebook_status *status) {
  (void)ble_br_gap_call(prv_get_status_call, status);
}
