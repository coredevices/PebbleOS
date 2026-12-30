/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "peer.h"
#include "reconnect.h"

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/link.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

#include <host/ble_br_gap.h>
#include <host/ble_hs.h>

PBL_LOG_MODULE_DEFINE(bt_link, CONFIG_BT_LINK_LOG_LEVEL);

static_assert(PBL_BT_LINK_ADDR_LEN == BLE_DEV_ADDR_LEN, "address length");

/* An idle link is put in sniff mode after a while, to meet twice a second: units of 0.625 ms */
#define SNIFF_IDLE_MS  5000U
#define SNIFF_INTERVAL 798U
#define SNIFF_ATTEMPT  4U
#define SNIFF_TIMEOUT  1U
/* A peer that picks a shorter interval than this is asked again, a few times */
#define SNIFF_INTERVAL_MIN 100U
#define SNIFF_RETRIES      3U

#define DISCOVERABLE_TIMEOUT_S CONFIG_BT_LINK_DISCOVERABLE_TIMEOUT_S

/* As many links as the host takes */
#define LINKS MYNEWT_VAL(BLE_BREDR_MAX_CONNECTIONS)

/* A link to a peer, or the attempts to get one */
struct link {
  bool used;
  uint16_t handle;
  uint8_t peer[BLE_DEV_ADDR_LEN];
  bool encrypted;
  /* The link being set up is for the clients to connect their services over */
  bool connect_services;
  /* What getting back to the peer waited for is there */
  bool ready;
  /* The application wants no link, also not the one being set up */
  bool unwanted;
  bool paging;
  bool sniffing;
  uint8_t sniff_retries;
  /* Clients that keep the link out of sniff mode */
  uint8_t busy;
  /* Getting back to the peer */
  struct reconnect reconnect;
  /* A wait of the sequence is under way: its timeout is one to act on */
  bool reconnect_waiting;
  struct pbl_delayed_work reconnect_work;
  struct pbl_delayed_work sniff_work;
};

static ble_br_gap_event_fn *s_gap_event_fn;
static void *s_gap_event_arg;
static struct pbl_bt_link_listener *s_listeners;
/* Listeners whose service getting back to a peer waits for */
static unsigned int s_gates;

/*
 * All of the state below belongs to the host thread: the events of the host come there, and
 * the functions and the timeouts hop to it.
 */
static struct link s_links[LINKS];
/* The peer to go back to, or the one seen last */
static uint8_t s_last[BLE_DEV_ADDR_LEN];
static bool s_last_known;
static bool s_listening;
static bool s_discoverable;
/* The time it is discoverable for runs: its timeout is one to act on */
static bool s_discoverable_waiting;
static struct pbl_delayed_work s_discoverable_work;

static struct link *prv_find(const uint8_t *addr) {
  for (size_t i = 0U; i < LINKS; i++) {
    if (s_links[i].used && memcmp(s_links[i].peer, addr, sizeof(s_links[i].peer)) == 0) {
      return &s_links[i];
    }
  }

  return nullptr;
}

static struct link *prv_find_handle(uint16_t handle) {
  for (size_t i = 0U; i < LINKS; i++) {
    if (s_links[i].used && s_links[i].handle == handle) {
      return &s_links[i];
    }
  }

  return nullptr;
}

static unsigned int prv_links_up(void) {
  unsigned int up = 0U;

  for (size_t i = 0U; i < LINKS; i++) {
    if (s_links[i].used && s_links[i].handle != BLE_HS_CONN_HANDLE_NONE) {
      up++;
    }
  }

  return up;
}

/* Count wall time once even when more than one peer is connected. */
static void prv_update_radio_timers(void) {
  bool paging = false;
  bool connected = false;
  bool active = false;
  for (size_t i = 0; i < LINKS; ++i) {
    const struct link *link = &s_links[i];
    if (!link->used) {
      continue;
    }
    paging |= link->paging;
    if (link->handle != BLE_HS_CONN_HANDLE_NONE) {
      connected = true;
      active |= !link->sniffing;
    }
  }
  if (paging) {
    PBL_ANALYTICS_TIMER_START(bt_classic_page_time_ms);
  } else {
    PBL_ANALYTICS_TIMER_STOP(bt_classic_page_time_ms);
  }
  if (connected) {
    PBL_ANALYTICS_TIMER_START(bt_classic_connected_time_ms);
  } else {
    PBL_ANALYTICS_TIMER_STOP(bt_classic_connected_time_ms);
  }
  if (connected && !active) {
    PBL_ANALYTICS_TIMER_START(bt_classic_sniff_time_ms);
  } else {
    PBL_ANALYTICS_TIMER_STOP(bt_classic_sniff_time_ms);
  }
}

/*
 * Gives the link of a peer, a new one if it has none. When all are taken, a peer the device only
 * waits to try again gives its place: the one that is there, or asked for, comes first.
 */
static struct link *prv_get(const uint8_t *addr) {
  struct link *link = prv_find(addr);

  if (link != nullptr) {
    return link;
  }

  for (size_t i = 0U; i < LINKS && link == nullptr; i++) {
    if (!s_links[i].used) {
      link = &s_links[i];
    }
  }
  for (size_t i = 0U; i < LINKS && link == nullptr; i++) {
    if (s_links[i].handle == BLE_HS_CONN_HANDLE_NONE &&
        s_links[i].reconnect.state != RECONNECT_PAGING) {
      link = &s_links[i];
    }
  }
  if (link == nullptr) {
    return nullptr;
  }

  (void)pbl_delayed_work_cancel(&link->reconnect_work);
  link->reconnect_waiting = false;
  link->used = true;
  link->paging = false;
  link->handle = BLE_HS_CONN_HANDLE_NONE;
  memcpy(link->peer, addr, sizeof(link->peer));
  link->encrypted = false;
  link->connect_services = false;
  link->ready = false;
  link->unwanted = false;
  link->sniffing = false;
  link->busy = 0U;
  pbl_bt_link__reconnect_end(&link->reconnect);

  return link;
}

/* A peer with neither a link nor attempts to get one leaves its place. */
static void prv_release_if_idle(struct link *link) {
  if (link->handle == BLE_HS_CONN_HANDLE_NONE && link->reconnect.state == RECONNECT_IDLE &&
      !link->unwanted) {
    link->used = false;
  }
}

static void prv_set_last(const uint8_t *addr) {
  memcpy(s_last, addr, sizeof(s_last));
  s_last_known = true;
}

/* No peer can connect once the host has all the links it takes: scanning would only cost power */
static int prv_scan_update(void) {
  uint8_t mode = BLE_BR_GAP_SCAN_NONE;

  if (s_listening && prv_links_up() < LINKS) {
    mode = BLE_BR_GAP_SCAN_PAGE;
    if (s_discoverable) {
      mode |= BLE_BR_GAP_SCAN_INQUIRY;
    }
  }

  const int rc = ble_br_gap_set_scan_mode(mode);
  if (rc != 0) {
    PBL_LOG_WRN("Classic scan mode %u failed (%d)", (unsigned)mode, rc);
    return -EIO;
  }
  if (mode != BLE_BR_GAP_SCAN_NONE) {
    PBL_ANALYTICS_TIMER_START(bt_classic_scan_time_ms);
  } else {
    PBL_ANALYTICS_TIMER_STOP(bt_classic_scan_time_ms);
  }
  return 0;
}

static void prv_emit(const struct pbl_bt_link_event *event) {
  for (struct pbl_bt_link_listener *l = s_listeners; l != nullptr; l = l->next) {
    l->fn(event, l->arg);
  }
}

static void prv_emit_link(enum pbl_bt_link_event_type type, const struct link *link) {
  const struct pbl_bt_link_event event = {
    .type = type,
    .addr = link->peer,
    .conn_handle = link->handle,
  };

  prv_emit(&event);
}

/* Has the next attempt made after a while, if there is one. */
static void prv_reconnect_wait(struct link *link, uint32_t delay_ms) {
  if (delay_ms == 0U) {
    prv_release_if_idle(link);
    return;
  }

  PBL_LOG_DBG("Next attempt in %u ms", (unsigned int)delay_ms);
  link->reconnect_waiting = true;
  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &link->reconnect_work, PBL_MSEC(delay_ms));
}

static void prv_ready(struct link *link) {
  link->ready = true;
  pbl_bt_link__reconnect_end(&link->reconnect);
}

/* Has the clients connect their services over the link. */
static void prv_services(struct link *link) {
  prv_emit_link(PBL_BT_LINK_EVENT_SERVICES, link);
  if (s_gates != 0U) {
    return;
  }

  /* No client secures the link, or says when it is done: the link is all there is to wait for */
  if (link->encrypted) {
    prv_ready(link);
  } else if (ble_br_gap_security_initiate(link->handle) != 0) {
    prv_reconnect_wait(link, pbl_bt_link__reconnect_service_failed(&link->reconnect));
  }
}

/* Pages the peer, unless a connection with it is already being set up, e.g. one it asked for. */
static int prv_connect(struct link *link) {
  int rc;

  link->unwanted = false;
  link->connect_services = true;
  rc = ble_br_gap_connect(link->peer);
  if (rc == 0) {
    link->paging = true;
    PBL_ANALYTICS_ADD(bt_classic_page_count, 1);
    prv_update_radio_timers();
  } else if (rc != BLE_HS_EALREADY) {
    PBL_ANALYTICS_ADD(bt_classic_connect_failure_count, 1);
    PBL_LOG_WRN("Classic page rejected (%d)", rc);
    link->connect_services = false;
    return -EIO;
  }

  return 0;
}

static void prv_page(struct link *link) {
  if (prv_connect(link) != 0) {
    prv_reconnect_wait(link, pbl_bt_link__reconnect_page_failed(&link->reconnect));
  }
}

/* The peer may not answer at once, e.g. while it still holds the old connection */
static void prv_reconnect_step(struct link *link) {
  switch (pbl_bt_link__reconnect_timeout(&link->reconnect, link->handle != BLE_HS_CONN_HANDLE_NONE,
                                         link->ready)) {
    case RECONNECT_PAGE:
      prv_page(link);
      break;
    case RECONNECT_CONNECT_SERVICE:
      /* The link stayed, or the peer came back by itself, without its service */
      prv_services(link);
      break;
    default:
      break;
  }
}

static int prv_reconnect_timeout_call(void *arg) {
  struct link *link = arg;

  /*
   * A timeout that was on its way when the wait was given up, or when another wait started, is
   * not one to act on
   */
  if (link->used && link->reconnect_waiting &&
      !pbl_delayed_work_is_pending(&link->reconnect_work)) {
    link->reconnect_waiting = false;
    prv_reconnect_step(link);
  }

  return 0;
}

static void prv_reconnect_timeout(struct pbl_work *work) {
  (void)ble_br_gap_call(prv_reconnect_timeout_call,
                        PBL_CONTAINER_OF(work, struct link, reconnect_work.work));
}

/* The peer may put the idle link in sniff mode itself; if it has not by now, ask for it */
static int prv_sniff_call(void *arg) {
  struct link *link = arg;

  if (!link->used || link->handle == BLE_HS_CONN_HANDLE_NONE || link->sniffing ||
      link->busy != 0U) {
    return 0;
  }

  const int rc =
      ble_br_gap_sniff(link->handle, SNIFF_INTERVAL, SNIFF_INTERVAL, SNIFF_ATTEMPT, SNIFF_TIMEOUT);
  if (rc != 0 && rc != BLE_HS_EALREADY) {
    PBL_LOG_WRN("Classic sniff request failed (%d)", rc);
  }

  return 0;
}

static void prv_sniff(struct pbl_work *work) {
  (void)ble_br_gap_call(prv_sniff_call, PBL_CONTAINER_OF(work, struct link, sniff_work.work));
}

static void prv_sniff_later(struct link *link) {
  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &link->sniff_work, PBL_MSEC(SNIFF_IDLE_MS));
}

static void prv_link_up(const struct ble_br_gap_event *event) {
  const struct pbl_bt_link_event failed = {
    .type = PBL_BT_LINK_EVENT_FAILED,
    .addr = event->connect.addr,
    .conn_handle = BLE_HS_CONN_HANDLE_NONE,
    .status = event->connect.status,
  };
  struct link *link = prv_find(event->connect.addr);
  if (link != nullptr) {
    link->paging = false;
  }

  if (event->connect.status != 0) {
    prv_update_radio_timers();
    PBL_ANALYTICS_ADD(bt_classic_connect_failure_count, 1);
    PBL_LOG_WRN("Classic connection failed (%d)", event->connect.status);
    prv_emit(&failed);
    link = prv_find(event->connect.addr);
    if (link == nullptr) {
      return;
    }

    link->unwanted = false;
    if (link->connect_services) {
      link->connect_services = false;
      prv_reconnect_wait(link, pbl_bt_link__reconnect_page_failed(&link->reconnect));
    } else {
      prv_release_if_idle(link);
    }
    return;
  }

  link = prv_get(event->connect.addr);
  if (link == nullptr) {
    /* The host took a link there is no place for */
    (void)ble_br_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    return;
  }

  link->sniffing = false;
  link->sniff_retries = SNIFF_RETRIES;
  prv_sniff_later(link);
  link->handle = event->connect.conn_handle;
  PBL_ANALYTICS_ADD(bt_classic_connect_count, 1);
  prv_update_radio_timers();
  (void)prv_scan_update();
  prv_set_last(link->peer);
  PBL_LOG_DBG("Connected");
  prv_emit_link(PBL_BT_LINK_EVENT_UP, link);

  /* Asked for before the application wanted none */
  if (link->unwanted) {
    link->unwanted = false;
    link->connect_services = false;
    (void)ble_br_gap_terminate(link->handle, BLE_ERR_REM_USER_CONN_TERM);
    return;
  }

  pbl_bt_link__reconnect_link_up(&link->reconnect);
  if (!link->connect_services) {
    return;
  }

  link->connect_services = false;
  prv_services(link);
}

static void prv_link_down(const struct ble_br_gap_event *event) {
  struct link *link = prv_find_handle(event->disconnect.conn_handle);
  struct pbl_bt_link_event out = {
    .type = PBL_BT_LINK_EVENT_DOWN,
    .conn_handle = event->disconnect.conn_handle,
    .down = {.reason = event->disconnect.reason},
  };
  enum reconnect_cause cause = RECONNECT_CAUSE_OTHER;

  if (link == nullptr) {
    return;
  }

  /* Out of range, or the peer turned its radio off: it may come back without noticing */
  if (event->disconnect.reason == BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO) ||
      event->disconnect.reason == BLE_HS_HCI_ERR(BLE_ERR_RD_CONN_TERM_PWROFF)) {
    cause = RECONNECT_CAUSE_LOST;
  } else if (event->disconnect.reason == BLE_HS_HCI_ERR(BLE_ERR_REM_USER_CONN_TERM)) {
    cause = RECONNECT_CAUSE_ENDED;
  }

  PBL_LOG_DBG("Disconnected, reason 0x%03x", (unsigned int)event->disconnect.reason);
  link->handle = BLE_HS_CONN_HANDLE_NONE;
  link->encrypted = false;
  link->ready = false;
  link->sniffing = false;
  link->busy = 0U;
  prv_update_radio_timers();
  (void)pbl_delayed_work_cancel(&link->sniff_work);
  (void)prv_scan_update();
  out.addr = link->peer;
  prv_emit(&out);

  prv_reconnect_wait(link, pbl_bt_link__reconnect_link_down(&link->reconnect, cause));
}

/* Whether encryption failed because the peer and the device do not, or no longer, trust each other
 */
static bool prv_untrusted(int status) {
  return status == BLE_HS_EAUTHEN || status == BLE_HS_HCI_ERR(BLE_ERR_AUTH_FAIL) ||
         status == BLE_HS_HCI_ERR(BLE_ERR_PINKEY_MISSING) ||
         status == BLE_HS_HCI_ERR(BLE_ERR_NO_PAIRING);
}

static void prv_link_encrypted(const struct ble_br_gap_event *event) {
  struct link *link = prv_find_handle(event->enc_change.conn_handle);
  int ret;

  if (link == nullptr) {
    return;
  }

  if (event->enc_change.status != 0 || !event->enc_change.encrypted) {
    link->encrypted = false;
    if (prv_untrusted(event->enc_change.status)) {
      /* Trying again would only ask the peer to pair again: that is for its user to start */
      PBL_LOG_WRN("Peer not trusted (%d)", event->enc_change.status);
      pbl_bt_link__reconnect_end(&link->reconnect);
      prv_emit_link(PBL_BT_LINK_EVENT_UNTRUSTED, link);
    } else if (s_gates == 0U && event->enc_change.status != 0) {
      prv_reconnect_wait(link, pbl_bt_link__reconnect_service_failed(&link->reconnect));
    }
    return;
  }

  link->encrypted = true;
  /* The one to go back to from now on */
  ret = pbl_bt_link__peer_set_last(link->peer);
  if (ret != 0) {
    PBL_LOG_ERR("Could not keep the peer (%d)", ret);
  }
  prv_set_last(link->peer);
  prv_emit_link(PBL_BT_LINK_EVENT_ENCRYPTED, link);
  if (s_gates == 0U) {
    prv_ready(link);
  }
}

static void prv_link_mode(const struct ble_br_gap_event *event) {
  struct link *link = prv_find_handle(event->mode_change.conn_handle);
  struct pbl_bt_link_event out = {
    .type = PBL_BT_LINK_EVENT_MODE,
    .conn_handle = event->mode_change.conn_handle,
    .mode = {
      .sniff = event->mode_change.sniff,
      .interval_ms = (uint32_t)event->mode_change.interval * 5U / 8U,
    },
  };

  if (link == nullptr) {
    return;
  }

  link->sniffing = event->mode_change.sniff;
  prv_update_radio_timers();
  out.addr = link->peer;
  prv_emit(&out);

  if (!link->sniffing) {
    prv_sniff_later(link);
    return;
  }

  /* A few times only: a peer that insists has its way */
  if ((link->busy != 0U || event->mode_change.interval < SNIFF_INTERVAL_MIN) &&
      link->sniff_retries > 0U) {
    link->sniff_retries--;
    (void)ble_br_gap_exit_sniff(link->handle);
  }
}

/* Runs on the host thread. */
static void prv_br_gap_event(const struct ble_br_gap_event *event, void *arg) {
  switch (event->type) {
    case BLE_BR_GAP_EVENT_CONNECT:
      prv_link_up(event);
      break;
    case BLE_BR_GAP_EVENT_DISCONNECT:
      prv_link_down(event);
      break;
    case BLE_BR_GAP_EVENT_ENC_CHANGE:
      prv_link_encrypted(event);
      break;
    case BLE_BR_GAP_EVENT_MODE_CHANGE:
      prv_link_mode(event);
      break;
    case BLE_BR_GAP_EVENT_LINK_KEY:
      /* From a Classic pairing, or derived from the keys of an LE one */
      if (prv_links_up() == 0U) {
        prv_set_last(event->link_key.addr);
      }
      break;
    default:
      break;
  }

  if (s_gap_event_fn != nullptr) {
    s_gap_event_fn(event, s_gap_event_arg);
  }
}

static int prv_set_discoverable(bool on) {
  const struct pbl_bt_link_event event = {
    .type = PBL_BT_LINK_EVENT_DISCOVERABLE,
    .conn_handle = BLE_HS_CONN_HANDLE_NONE,
    .discoverable = {.on = on},
  };
  const bool was = s_discoverable;
  int ret;

  s_discoverable = on;
  ret = prv_scan_update();
  if (ret == 0 && ble_br_gap_set_pairable(on) != 0) {
    ret = -EIO;
  }
  if (ret != 0) {
    s_discoverable = was;
    (void)prv_scan_update();
    return ret;
  }

  s_discoverable_waiting = on && DISCOVERABLE_TIMEOUT_S != 0;
  if (s_discoverable_waiting) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &s_discoverable_work,
                                      PBL_SEC(DISCOVERABLE_TIMEOUT_S));
  } else {
    (void)pbl_delayed_work_cancel(&s_discoverable_work);
  }
  prv_emit(&event);

  return 0;
}

static int prv_set_discoverable_call(void *arg) {
  return prv_set_discoverable(*(const bool *)arg);
}

static int prv_discoverable_timeout_call(void *arg) {
  /* A timeout that was on its way when the time was started again is not one to act on */
  if (s_discoverable_waiting && !pbl_delayed_work_is_pending(&s_discoverable_work)) {
    (void)prv_set_discoverable(false);
  }

  return 0;
}

static void prv_discoverable_timeout(struct pbl_work *work) {
  (void)ble_br_gap_call(prv_discoverable_timeout_call, nullptr);
}

void pbl_bt_link_init(ble_br_gap_event_fn *gap_event_fn, void *arg) {
  s_gap_event_fn = gap_event_fn;
  s_gap_event_arg = arg;
  for (size_t i = 0U; i < LINKS; i++) {
    pbl_delayed_work_init(&s_links[i].reconnect_work, prv_reconnect_timeout);
    pbl_delayed_work_init(&s_links[i].sniff_work, prv_sniff);
  }
  pbl_delayed_work_init(&s_discoverable_work, prv_discoverable_timeout);
  ble_br_gap_set_event_cb(prv_br_gap_event, nullptr);
}

void pbl_bt_link_listener_register(struct pbl_bt_link_listener *listener) {
  struct pbl_bt_link_listener **end = &s_listeners;

  while (*end != nullptr) {
    end = &(*end)->next;
  }
  listener->next = nullptr;
  *end = listener;
  if (listener->gates) {
    s_gates++;
  }
}

static int prv_start_call(void *arg) {
  struct link *link;
  int ret;

  if (!ble_br_gap_supported()) {
    return -ENOTSUP;
  }

  /* A pairing over Classic is only taken while the device can be found */
  if (ble_br_gap_set_pairable(s_discoverable) != 0) {
    return -EIO;
  }

  /* Peers that know the device connect; finding it is another matter */
  s_listening = true;
  ret = prv_scan_update();
  if (ret != 0) {
    s_listening = false;
    return ret;
  }

  /* Back to the peer it was with, which may also be the one to connect first */
  if (pbl_bt_link__peer_choose(s_last)) {
    s_last_known = true;
    link = prv_get(s_last);
    if (link != nullptr) {
      prv_emit_link(PBL_BT_LINK_EVENT_CONNECTING, link);
      pbl_bt_link__reconnect_begin(&link->reconnect);
      prv_reconnect_step(link);
    }
  }

  return 0;
}

int pbl_bt_link_start(void) {
  return ble_br_gap_call(prv_start_call, nullptr);
}

int pbl_bt_link_set_discoverable(bool on) {
  return ble_br_gap_call(prv_set_discoverable_call, &on);
}

static int prv_connect_call(void *arg) {
  const uint8_t *addr = arg;
  struct link *link;

  if (addr == nullptr) {
    if (!s_last_known) {
      return -ENOENT;
    }
    addr = s_last;
  }

  link = prv_get(addr);
  if (link == nullptr) {
    return -EBUSY;
  }
  prv_set_last(link->peer);

  if (link->handle != BLE_HS_CONN_HANDLE_NONE) {
    prv_services(link);
    return 0;
  }

  /* One attempt, or one more of those under way. A page in course is that attempt */
  if (link->reconnect.state == RECONNECT_PAGING) {
    link->unwanted = false;
    link->connect_services = true;
    return 0;
  }

  if (prv_connect(link) != 0) {
    prv_release_if_idle(link);
    return -EIO;
  }
  pbl_bt_link__reconnect_paging(&link->reconnect);

  return 0;
}

int pbl_bt_link_connect(const uint8_t *addr) {
  return ble_br_gap_call(prv_connect_call, (void *)addr);
}

static int prv_disconnect(struct link *link) {
  const bool reconnecting = link->reconnect.state != RECONNECT_IDLE;

  /* Also no link that is on its way: a page cannot be taken back */
  link->unwanted = link->reconnect.state == RECONNECT_PAGING;
  pbl_bt_link__reconnect_end(&link->reconnect);
  if (link->handle == BLE_HS_CONN_HANDLE_NONE) {
    prv_release_if_idle(link);
    return reconnecting ? 0 : -ENOTCONN;
  }

  return ble_br_gap_terminate(link->handle, BLE_ERR_REM_USER_CONN_TERM) == 0 ? 0 : -EIO;
}

static int prv_disconnect_call(void *arg) {
  const uint8_t *addr = arg;
  int ret = -ENOTCONN;

  for (size_t i = 0U; i < LINKS; i++) {
    struct link *link = &s_links[i];
    int one;

    if (!link->used || (addr != nullptr && memcmp(addr, link->peer, sizeof(link->peer)) != 0)) {
      continue;
    }

    one = prv_disconnect(link);
    if (one == -EIO || (one == 0 && ret == -ENOTCONN)) {
      ret = one;
    }
  }

  return ret;
}

int pbl_bt_link_disconnect(const uint8_t *addr) {
  return ble_br_gap_call(prv_disconnect_call, (void *)addr);
}

static int prv_stop_call(void *arg) {
  int ret = 0;

  s_listening = false;
  if (s_discoverable) {
    ret = prv_set_discoverable(false);
  } else {
    ret = prv_scan_update();
  }

  if (prv_disconnect_call(nullptr) == -EIO) {
    ret = -EIO;
  }

  return ret;
}

int pbl_bt_link_stop(void) {
  return ble_br_gap_call(prv_stop_call, nullptr);
}

static int prv_client_ready_call(void *arg) {
  struct link *link = prv_find(arg);

  if (link != nullptr) {
    prv_ready(link);
  }

  return 0;
}

void pbl_bt_link_client_ready(const uint8_t *addr) {
  (void)ble_br_gap_call(prv_client_ready_call, (void *)addr);
}

static int prv_client_failed_call(void *arg) {
  struct link *link = prv_find(arg);

  if (link != nullptr) {
    prv_reconnect_wait(link, pbl_bt_link__reconnect_service_failed(&link->reconnect));
  }

  return 0;
}

void pbl_bt_link_client_failed(const uint8_t *addr) {
  (void)ble_br_gap_call(prv_client_failed_call, (void *)addr);
}

struct busy_args {
  const uint8_t *addr;
  bool busy;
};

static int prv_set_busy_call(void *arg) {
  const struct busy_args *args = arg;
  struct link *link = prv_find(args->addr);

  if (link == nullptr || link->handle == BLE_HS_CONN_HANDLE_NONE) {
    return 0;
  }

  if (args->busy) {
    if (link->busy < UINT8_MAX) {
      link->busy++;
    }
    if (link->sniffing) {
      link->sniff_retries = SNIFF_RETRIES;
      (void)ble_br_gap_exit_sniff(link->handle);
    }
  } else if (link->busy > 0U) {
    link->busy--;
    if (link->busy == 0U) {
      link->sniff_retries = SNIFF_RETRIES;
      prv_sniff_later(link);
    }
  }

  return 0;
}

void pbl_bt_link_set_busy(const uint8_t *addr, bool busy) {
  struct busy_args args = {.addr = addr, .busy = busy};

  (void)ble_br_gap_call(prv_set_busy_call, &args);
}

struct status_args {
  const uint8_t *addr;
  struct pbl_bt_link_status *status;
};

static int prv_get_status_call(void *arg) {
  const struct status_args *args = arg;
  struct pbl_bt_link_status *status = args->status;
  const uint8_t *addr = args->addr;
  const struct link *link;

  if (addr == nullptr) {
    if (!s_last_known) {
      return -ENOENT;
    }
    addr = s_last;
  }

  *status = (struct pbl_bt_link_status){.conn_handle = BLE_HS_CONN_HANDLE_NONE};
  memcpy(status->addr, addr, sizeof(status->addr));
  link = prv_find(addr);
  if (link == nullptr) {
    return addr == s_last ? 0 : -ENOENT;
  }

  status->up = link->handle != BLE_HS_CONN_HANDLE_NONE;
  status->encrypted = link->encrypted;
  status->sniff = link->sniffing;
  status->reconnecting = link->reconnect.state != RECONNECT_IDLE;
  status->conn_handle = link->handle;

  return 0;
}

int pbl_bt_link_get_status(const uint8_t *addr, struct pbl_bt_link_status *status) {
  struct status_args args = {.addr = addr, .status = status};

  return ble_br_gap_call(prv_get_status_call, &args);
}

struct peers_args {
  uint8_t (*addrs)[PBL_BT_LINK_ADDR_LEN];
  size_t max;
};

static int prv_get_peers_call(void *arg) {
  const struct peers_args *args = arg;
  size_t count = 0U;

  for (size_t i = 0U; i < LINKS && count < args->max; i++) {
    if (s_links[i].used) {
      memcpy(args->addrs[count], s_links[i].peer, PBL_BT_LINK_ADDR_LEN);
      count++;
    }
  }

  return (int)count;
}

size_t pbl_bt_link_get_peers(uint8_t (*addrs)[PBL_BT_LINK_ADDR_LEN], size_t max) {
  struct peers_args args = {.addrs = addrs, .max = max};

  return (size_t)ble_br_gap_call(prv_get_peers_call, &args);
}

static int prv_is_discoverable_call(void *arg) {
  return s_discoverable ? 1 : 0;
}

bool pbl_bt_link_is_discoverable(void) {
  return ble_br_gap_call(prv_is_discoverable_call, nullptr) != 0;
}
