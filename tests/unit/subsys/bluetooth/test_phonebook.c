/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/link.h>
#include <pbl/bluetooth/phonebook.h>
#include <pbl/fs/fs.h>
#include <pbl/kernel/work.h>

#include <host/ble_br_gap.h>
#include <host/ble_br_pbap_pce.h>
#include <host/ble_hs.h>
#include <nimble/nimble_port.h>
#include <pbl_test.h>

#define CONN_HANDLE  7
#define OTHER_HANDLE 8

/* Where the last byte of the header of a copy is, which tells that the copy is whole */
#define COMPLETE_OFFSET 20

/* The file system: the two files of the copies, in memory, written as flash is */

struct file {
  bool exists;
  bool open;
  uint8_t data[CONFIG_BT_PHONEBOOK_FILE_SIZE];
  size_t size;
  size_t pos;
};

static const char *const s_paths[2] = {
  CONFIG_BT_PHONEBOOK_FILE ".0",
  CONFIG_BT_PHONEBOOK_FILE ".1",
};
static struct file s_files[2];
static unsigned int s_creates;
static unsigned int s_writes;
static unsigned int s_reads;
/* Whether what runs is the host thread, which is not to write to the files */
static bool s_on_host;
/* What making a file gives */
static int s_create_ret;
/* What writing to a file gives, when it fails */
static int s_write_ret;

static struct file *prv_file(const char *path) {
  for (size_t i = 0U; i < 2U; i++) {
    if (strcmp(path, s_paths[i]) == 0) {
      return &s_files[i];
    }
  }
  pbl_test_fail("not a file of the copies");
  return nullptr;
}

int pbl_fs_open(struct pbl_fs_file *file, const char *path, uint32_t flags) {
  struct file *f = prv_file(path);

  if (!f->exists) {
    if ((flags & PBL_FS_O_CREATE) == 0U) {
      return -ENOENT;
    }
    pbl_test_assert(!s_on_host);
    if (s_create_ret != 0) {
      return s_create_ret;
    }
    f->exists = true;
    f->size = 0U;
    s_creates++;
  }
  pbl_test_assert(!f->open);
  f->open = true;
  f->pos = 0U;
  file->filep = f;

  return 0;
}

int pbl_fs_close(struct pbl_fs_file *file) {
  struct file *f = file->filep;

  pbl_test_assert(f->open);
  f->open = false;

  return 0;
}

int pbl_fs_truncate(struct pbl_fs_file *file, off_t length) {
  struct file *f = file->filep;

  pbl_test_assert(f->open);
  pbl_test_assert(!s_on_host);
  pbl_test_assert_eq(f->size, 0);
  pbl_test_assert_eq(length, CONFIG_BT_PHONEBOOK_FILE_SIZE);
  f->size = (size_t)length;
  memset(f->data, 0xff, f->size);

  return 0;
}

off_t pbl_fs_seek(struct pbl_fs_file *file, off_t offset, int whence) {
  struct file *f = file->filep;

  pbl_test_assert(f->open);
  pbl_test_assert_eq(whence, PBL_FS_SEEK_SET);
  pbl_test_assert((size_t)offset <= f->size);
  f->pos = (size_t)offset;

  return offset;
}

ssize_t pbl_fs_read(struct pbl_fs_file *file, void *buf, size_t len) {
  struct file *f = file->filep;

  pbl_test_assert(f->open);
  len = len < f->size - f->pos ? len : f->size - f->pos;
  memcpy(buf, &f->data[f->pos], len);
  f->pos += len;
  s_reads++;

  return (ssize_t)len;
}

ssize_t pbl_fs_write(struct pbl_fs_file *file, const void *buf, size_t len) {
  struct file *f = file->filep;
  const uint8_t *bytes = buf;

  pbl_test_assert(f->open);
  pbl_test_assert(!s_on_host);
  if (s_write_ret != 0) {
    return s_write_ret;
  }
  if (f->pos + len > f->size) {
    return -EFBIG;
  }
  for (size_t i = 0U; i < len; i++) {
    /* As on flash: bits only go from one to zero */
    pbl_test_assert_eq(f->data[f->pos + i] & bytes[i], bytes[i]);
    f->data[f->pos + i] = bytes[i];
  }
  f->pos += len;
  s_writes++;

  return (ssize_t)len;
}

int pbl_fs_unlink(const char *path) {
  struct file *f = prv_file(path);

  pbl_test_assert(!f->open);
  if (!f->exists) {
    return -ENOENT;
  }
  pbl_test_assert(!s_on_host);
  f->exists = false;

  return 0;
}

static unsigned int prv_files(void) {
  return (s_files[0].exists ? 1U : 0U) + (s_files[1].exists ? 1U : 0U);
}

/* The host: what it is asked last, and the event the subsystem wants run on its thread */

enum request {
  REQUEST_NONE,
  REQUEST_CONNECT,
  REQUEST_DISCONNECT,
  REQUEST_PULL,
  REQUEST_LISTING,
  REQUEST_ABORT,
};

static ble_br_pbap_pce_event_fn *s_pbap_fn;
static uint16_t s_request_handle;
static enum request s_request;
static int s_requests;
static char s_request_name[64];
static char s_request_search[64];
static struct ble_br_pbap_pce_pull_params s_pull_params;
static int s_request_rc;
static struct ble_npl_eventq s_eventq;
static struct ble_npl_event *s_pending;

/* The host runs what it is asked to in place: the tests are its thread */
int ble_br_gap_call(ble_br_gap_call_fn *fn, void *arg) {
  const bool on_host = s_on_host;
  int ret;

  s_on_host = true;
  ret = fn(arg);
  s_on_host = on_host;

  return ret;
}

/* The pieces of an object are asked for one at a time: whether one waits for the next */
static bool s_paced;
static bool s_piece_waits;
static unsigned int s_nexts;

int ble_br_pbap_pce_set_flow_control(uint16_t conn_handle, bool manual) {
  s_paced = manual;
  return 0;
}

int ble_br_pbap_pce_next(uint16_t conn_handle) {
  if (!s_piece_waits) {
    return BLE_HS_EALREADY;
  }
  s_piece_waits = false;
  s_nexts++;

  return 0;
}

static void prv_requested(uint16_t conn_handle, enum request request, const char *name) {
  s_request_handle = conn_handle;
  s_request = request;
  s_requests++;
  snprintf(s_request_name, sizeof(s_request_name), "%s", name);
}

int ble_br_pbap_pce_init(ble_br_pbap_pce_event_fn *cb, void *cb_arg) {
  s_pbap_fn = cb;
  return 0;
}

int ble_br_pbap_pce_connect(uint16_t conn_handle) {
  prv_requested(conn_handle, REQUEST_CONNECT, "");
  return s_request_rc;
}

int ble_br_pbap_pce_disconnect(uint16_t conn_handle) {
  prv_requested(conn_handle, REQUEST_DISCONNECT, "");
  return s_request_rc;
}

int ble_br_pbap_pce_pull_phonebook(uint16_t conn_handle, const char *name,
                                   const struct ble_br_pbap_pce_pull_params *params) {
  prv_requested(conn_handle, REQUEST_PULL, name);
  s_pull_params = *params;
  return s_request_rc;
}

int ble_br_pbap_pce_pull_vcard_listing(uint16_t conn_handle, const char *folder,
                                       const struct ble_br_pbap_pce_listing_params *params) {
  pbl_test_assert_eq(params->search_attr, BLE_BR_PBAP_PCE_SEARCH_NUMBER);
  pbl_test_assert_eq(params->max_list_count, 1);
  prv_requested(conn_handle, REQUEST_LISTING, folder);
  snprintf(s_request_search, sizeof(s_request_search), "%s", params->search_value);
  return s_request_rc;
}

int ble_br_pbap_pce_abort(uint16_t conn_handle) {
  prv_requested(conn_handle, REQUEST_ABORT, "");
  return 0;
}

struct ble_npl_eventq *nimble_port_get_dflt_eventq(void) {
  return &s_eventq;
}

void npl_pbl_eventq_put(struct ble_npl_eventq *evq, struct ble_npl_event *ev) {
  pbl_test_assert_ptr_eq(evq, &s_eventq);
  s_pending = ev;
}

/* Runs what waits for the host thread. */
static void prv_host(void) {
  struct ble_npl_event *event = s_pending;

  s_pending = nullptr;
  if (event != nullptr) {
    s_on_host = true;
    event->fn(event);
    s_on_host = false;
  }
}

/* An event of the phone book of the peer, on the host thread */
static void prv_pbap(const struct ble_br_pbap_pce_event *event) {
  s_on_host = true;
  s_pbap_fn(event, nullptr);
  s_on_host = false;
}

/*
 * The work queue: the wait before the phone book is asked for again, over when the test says,
 * and the work of the store, which runs after each event unless the test holds it
 */

struct pbl_workq pbl_sys_workq;

static struct pbl_work *s_store_work;
static bool s_store_work_pending;
static bool s_store_work_held;

void pbl_work_init(struct pbl_work *work, pbl_work_fn_t fn) {
  work->fn = fn;
  s_store_work = work;
  s_store_work_pending = false;
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  const bool pending = s_store_work_pending;

  pbl_test_assert_ptr_eq(q, &pbl_sys_workq);
  pbl_test_assert_ptr_eq(work, s_store_work);
  s_store_work_pending = true;

  return !pending;
}

/* Runs the work of the store, and what it queues meanwhile. */
static void prv_store_runs(void) {
  pbl_test_assert(!s_on_host);
  while (s_store_work_pending) {
    s_store_work_pending = false;
    s_store_work->fn(s_store_work);
  }
}

static void prv_store_follows(void) {
  if (!s_store_work_held) {
    prv_store_runs();
  }
}

static struct pbl_delayed_work *s_work;
static pbl_work_fn_t s_work_fn;
static bool s_work_due;

void pbl_delayed_work_init(struct pbl_delayed_work *dwork, pbl_work_fn_t fn) {
  s_work = dwork;
  s_work_fn = fn;
  s_work_due = false;
}

bool pbl_delayed_work_reschedule(struct pbl_workq *q, struct pbl_delayed_work *dwork,
                                 pbl_timeout_t delay) {
  pbl_test_assert_ptr_eq(dwork, s_work);
  s_work_due = true;
  return true;
}

bool pbl_delayed_work_cancel(struct pbl_delayed_work *dwork) {
  pbl_test_assert_ptr_eq(dwork, s_work);
  s_work_due = false;
  return true;
}

/* Returns whether a wait was under way. */
static bool prv_time_passes(void) {
  const bool due = s_work_due;

  s_work_due = false;
  if (due) {
    s_work_fn(&s_work->work);
  }

  return due;
}

/* What the subsystem tells, one event after the other */

static char s_log[512];
static int s_listener_events;
static struct pbl_bt_phonebook_listener s_listener;

static void prv_event(const struct pbl_bt_phonebook_event *event, void *arg) {
  char *end = &s_log[strlen(s_log)];
  const size_t room = sizeof(s_log) - strlen(s_log);

  pbl_test_assert_ptr_eq(arg, s_log);
  switch (event->type) {
    case PBL_BT_PHONEBOOK_EVENT_CONNECTED:
      snprintf(end, room, "connected(%d,%s);", event->connected.status,
               event->connected.l2cap ? "l2cap" : "rfcomm");
      break;
    case PBL_BT_PHONEBOOK_EVENT_DISCONNECTED:
      snprintf(end, room, "disconnected;");
      break;
    case PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE:
      snprintf(end, room, "up_to_date(%u);", event->up_to_date.numbers);
      break;
    case PBL_BT_PHONEBOOK_EVENT_SYNC_DONE:
      snprintf(end, room, "sync(%d,%u,%u,%u);", event->sync.status, event->sync.contacts,
               event->sync.numbers, event->sync.left_out);
      break;
    case PBL_BT_PHONEBOOK_EVENT_LOOKUP:
      snprintf(end, room, "lookup(%d,%s,%s,%s);", event->lookup.status, event->lookup.number,
               event->lookup.name != nullptr ? event->lookup.name : "-",
               event->lookup.origin == PBL_BT_PHONEBOOK_ORIGIN_LOCAL ? "local" : "remote");
      break;
    case PBL_BT_PHONEBOOK_EVENT_ENTRIES:
      snprintf(end, room, "entries(%d,%u);", event->entries.status, event->entries.count);
      break;
  }
}

static void prv_listener_event(const struct pbl_bt_phonebook_event *event, void *arg) {
  pbl_test_assert_ptr_eq(arg, &s_listener_events);
  s_listener_events++;
}

static void prv_expect(const char *log) {
  pbl_test_assert_str_eq(s_log, log);
  s_log[0] = '\0';
}

/* The same, with a code of the stack in it */
static void prv_expect_status(const char *format, int status) {
  char log[128];

  snprintf(log, sizeof(log), format, status);
  prv_expect(log);
}

static void prv_expect_request(enum request request, const char *name) {
  pbl_test_assert_eq(s_request, request);
  pbl_test_assert_str_eq(s_request_name, name);
  s_request = REQUEST_NONE;
}

static const uint8_t s_peer[6] = {1, 2, 3, 4, 5, 6};
static const uint8_t s_other[6] = {9, 2, 3, 4, 5, 6};
static const uint8_t s_third[6] = {8, 2, 3, 4, 5, 6};

static const char s_book[] =
    "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ann Lee\r\nTEL:+34 600 111 222\r\nTEL:911222333\r\n"
    "END:VCARD\r\nBEGIN:VCARD\r\nVERSION:3.0\r\nFN:Bob\r\nTEL:911222333\r\nEND:VCARD\r\n";

/* The link, which the subsystem follows */
static struct pbl_bt_link_listener *s_link_listener;

void pbl_bt_link_listener_register(struct pbl_bt_link_listener *listener) {
  pbl_test_assert_ptr_eq(s_link_listener, nullptr);
  pbl_test_assert(!listener->gates);
  s_link_listener = listener;
}

/* How many times the link of a peer was asked to stay active, less the times it was let go */
static int s_busy;
static uint8_t s_busy_peer[6];

void pbl_bt_link_set_busy(const uint8_t *addr, bool busy) {
  memcpy(s_busy_peer, addr, sizeof(s_busy_peer));
  s_busy += busy ? 1 : -1;
  pbl_test_assert(s_busy == 0 || s_busy == 1);
}

static void prv_link_of(uint16_t handle, enum pbl_bt_link_event_type type, const uint8_t *peer) {
  const struct pbl_bt_link_event event = {
    .type = type,
    .addr = peer,
    .conn_handle = handle,
  };

  s_on_host = true;
  s_link_listener->fn(&event, s_link_listener->arg);
  s_on_host = false;
}

static void prv_link(enum pbl_bt_link_event_type type, const uint8_t *peer) {
  prv_link_of(CONN_HANDLE, type, peer);
}

static void prv_link_down(void) {
  prv_link_of(CONN_HANDLE, PBL_BT_LINK_EVENT_DOWN, nullptr);
}

/* The link to a peer is encrypted, and the peer gives access to its phone book. */
static void prv_connected(const uint8_t *peer) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_CONNECT,
    .conn_handle = CONN_HANDLE,
    .connect = {.transport = BLE_BR_PBAP_PCE_TRANSPORT_L2CAP},
  };

  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, peer);
  prv_expect_request(REQUEST_CONNECT, "");
  prv_pbap(&event);
  prv_store_follows();
}

static void prv_disconnected(void) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_DISCONNECT,
    .conn_handle = CONN_HANDLE,
  };

  prv_pbap(&event);
  prv_store_follows();
}

static void prv_refused(int status) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_CONNECT,
    .conn_handle = CONN_HANDLE,
    .connect = {.status = status},
  };

  prv_pbap(&event);
  prv_store_follows();
}

static void prv_data(const char *data, size_t len) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_DATA,
    .conn_handle = CONN_HANDLE,
    .data = {.data = (const uint8_t *)data, .len = (uint16_t)len},
  };

  /* The peer holds each piece back until it is asked for */
  pbl_test_assert(s_paced);
  pbl_test_assert(!s_piece_waits);
  s_piece_waits = true;
  prv_pbap(&event);
  prv_store_follows();
}

static void prv_complete(int status) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_COMPLETE,
    .conn_handle = CONN_HANDLE,
    .complete = {.status = status},
  };

  prv_pbap(&event);
  prv_store_follows();
}

static void prv_complete_size(uint16_t size) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_COMPLETE,
    .conn_handle = CONN_HANDLE,
    .complete = {.flags = BLE_BR_PBAP_PCE_COMPLETE_F_PHONEBOOK_SIZE, .phonebook_size = size},
  };

  prv_pbap(&event);
  prv_store_follows();
}

/* A peer with that many entries connects, and gives its phone book when asked. */
static void prv_connect_and_sync(const uint8_t *peer, uint16_t size, const char *book) {
  prv_connected(peer);
  prv_expect("connected(0,l2cap);");
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(s_pull_params.max_list_count, 0);

  prv_complete_size(size);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(s_pull_params.max_list_count, BLE_BR_PBAP_PCE_LIST_COUNT_ALL);
  pbl_test_assert_eq(s_pull_params.format, BLE_BR_PBAP_PCE_FORMAT_VCARD30);
  pbl_test_assert(s_pull_params.filter != 0U);

  prv_data(book, strlen(book));
  prv_complete(0);
}

static int prv_lookup(const char *number, char *name) {
  return pbl_bt_phonebook_lookup(nullptr, number, name, PBL_BT_PHONEBOOK_NAME_MAX + 1U, false);
}

static unsigned int prv_numbers(void) {
  struct pbl_bt_phonebook_status status;

  pbl_bt_phonebook_get_status(&status);

  return status.numbers;
}

PBL_TEST_SETUP(phonebook) {
  memset(s_files, 0, sizeof(s_files));
  s_creates = 0U;
  s_writes = 0U;
  s_reads = 0U;
  s_busy = 0;
  s_request = REQUEST_NONE;
  s_requests = 0;
  s_request_rc = 0;
  s_pending = nullptr;
  s_log[0] = '\0';
  s_listener_events = 0;
  s_on_host = false;
  s_create_ret = 0;
  s_write_ret = 0;
  s_paced = false;
  s_piece_waits = false;
  s_nexts = 0U;
  s_store_work_held = false;

  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  if (s_listener.fn == nullptr) {
    s_listener.fn = prv_listener_event;
    s_listener.arg = &s_listener_events;
    pbl_bt_phonebook_listener_register(&s_listener);
  }
}

PBL_TEST_TEARDOWN(phonebook) {
  /* What a test left under way ends here, and with it what kept the link active */
  s_store_work_held = false;
  s_piece_waits = false;
  prv_disconnected();
  pbl_test_assert_eq(s_busy, 0);
  prv_link_of(OTHER_HANDLE, PBL_BT_LINK_EVENT_DOWN, nullptr);
  prv_link_down();
  pbl_bt_phonebook_pause(false);
  prv_host();
  prv_store_runs();
  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  pbl_test_assert(!s_files[0].open);
  pbl_test_assert(!s_files[1].open);
}

PBL_TEST(phonebook, empty_at_first) {
  struct pbl_bt_phonebook_status status;
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(!status.connected);
  pbl_test_assert(!status.syncing);
  pbl_test_assert_eq(status.numbers, 0);
  pbl_test_assert_eq(prv_lookup("600111222", name), -ENOENT);
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_phonebook_entries("pb"), -ENOTCONN);
  pbl_test_assert_eq(pbl_bt_phonebook_disconnect(), -ENOTCONN);
}

PBL_TEST(phonebook, connects_once_the_link_is_encrypted) {
  prv_link(PBL_BT_LINK_EVENT_UP, s_peer);
  prv_link(PBL_BT_LINK_EVENT_SERVICES, s_peer);
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  prv_expect_request(REQUEST_CONNECT, "");

  /* Once */
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  prv_link(PBL_BT_LINK_EVENT_SERVICES, s_peer);
  pbl_test_assert_eq(s_requests, 1);

  /* And again over the next link */
  prv_link_down();
  prv_link(PBL_BT_LINK_EVENT_SERVICES, s_peer);
  pbl_test_assert_eq(s_requests, 1);
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  prv_expect_request(REQUEST_CONNECT, "");
}

PBL_TEST(phonebook, the_link_of_another_peer_is_left_alone) {
  struct pbl_bt_link_event event = {.addr = s_other, .conn_handle = OTHER_HANDLE};

  prv_connected(s_peer);
  s_requests = 0;

  event.type = PBL_BT_LINK_EVENT_UP;
  s_link_listener->fn(&event, s_link_listener->arg);
  event.type = PBL_BT_LINK_EVENT_ENCRYPTED;
  s_link_listener->fn(&event, s_link_listener->arg);
  event.type = PBL_BT_LINK_EVENT_SERVICES;
  s_link_listener->fn(&event, s_link_listener->arg);
  pbl_test_assert_eq(s_requests, 0);

  /* The phone book of the first peer stays when the other one leaves */
  event.type = PBL_BT_LINK_EVENT_DOWN;
  s_link_listener->fn(&event, s_link_listener->arg);
  pbl_test_assert_eq(pbl_bt_phonebook_disconnect(), 0);
  prv_expect_request(REQUEST_DISCONNECT, "");
}

PBL_TEST(phonebook, connection_refused) {
  const struct ble_br_pbap_pce_event event = {
    .type = BLE_BR_PBAP_PCE_EVENT_CONNECT,
    .conn_handle = CONN_HANDLE,
    .connect = {.status = BLE_HS_EAUTHOR},
  };
  struct pbl_bt_phonebook_status status;

  /* By the host */
  s_request_rc = BLE_HS_ENOTCONN;
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  s_request_rc = 0;
  prv_expect_status("connected(%d,rfcomm);", BLE_HS_ENOTCONN);

  /* By the peer: asked again when the services are */
  prv_link(PBL_BT_LINK_EVENT_SERVICES, s_peer);
  prv_expect_request(REQUEST_CONNECT, "");
  prv_pbap(&event);
  prv_store_follows();
  prv_expect_status("connected(%d,rfcomm);", BLE_HS_EAUTHOR);
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(!status.connected);

  prv_link(PBL_BT_LINK_EVENT_SERVICES, s_peer);
  prv_expect_request(REQUEST_CONNECT, "");
}

PBL_TEST(phonebook, syncs_once_connected) {
  struct pbl_bt_phonebook_status status;
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connected(s_peer);
  prv_complete_size(3U);
  s_request = REQUEST_NONE;

  /* What came so far is not a copy yet */
  for (size_t i = 0U; i < sizeof(s_book) - 1U; i += 10U) {
    prv_data(&s_book[i], sizeof(s_book) - 1U - i < 10U ? sizeof(s_book) - 1U - i : 10U);
    if (i == 90U) {
      pbl_bt_phonebook_get_status(&status);
      pbl_test_assert(status.syncing);
      pbl_test_assert_eq(status.numbers, 0);
      pbl_test_assert_eq(prv_lookup("0034600111222", name), -ENOENT);
      pbl_test_assert_eq(s_busy, 1);
      pbl_test_assert_mem_eq(s_busy_peer, s_peer, sizeof(s_peer));
    }
  }
  prv_expect("connected(0,l2cap);");
  prv_complete(0);
  pbl_test_assert_eq(s_busy, 0);

  /* A number that came twice is found with the name that came last */
  prv_expect("sync(0,2,3,0);");
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(status.connected);
  pbl_test_assert(!status.syncing);
  pbl_test_assert(status.peer);
  pbl_test_assert_mem_eq(status.addr, s_peer, sizeof(s_peer));
  pbl_test_assert_eq(status.numbers, 3);
  pbl_test_assert_eq(s_listener_events, 2);
  pbl_test_assert_eq(prv_files(), 1);

  pbl_test_assert_eq(prv_lookup("600111222", name), 0);
  pbl_test_assert_str_eq(name, "Ann Lee");
  pbl_test_assert_eq(prv_lookup("+34911222333", name), 0);
  pbl_test_assert_str_eq(name, "Bob");
  pbl_test_assert_eq(prv_lookup("600111223", name), -ENOENT);
  pbl_test_assert_eq(prv_lookup("", name), -ENOENT);
}

PBL_TEST(phonebook, a_name_is_cut_to_the_room_given) {
  char name[8];

  prv_connect_and_sync(s_peer, 3U, s_book);
  memset(name, 'x', sizeof(name));
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "600111222", name, 4U, false), 0);
  pbl_test_assert_str_eq(name, "Ann");
}

PBL_TEST(phonebook, up_to_date_for_the_same_peer_and_size_only) {
  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");
  prv_disconnected();
  prv_expect("disconnected;");

  /* Also after a restart */
  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  pbl_test_assert_eq(prv_numbers(), 3);

  prv_connected(s_peer);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_complete_size(3U);
  prv_expect("connected(0,l2cap);up_to_date(3);");
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_disconnected();
  prv_expect("disconnected;");

  /* Another number of entries */
  prv_connected(s_peer);
  prv_complete_size(4U);
  pbl_test_assert_eq(s_pull_params.max_list_count, BLE_BR_PBAP_PCE_LIST_COUNT_ALL);
  prv_data(s_book, sizeof(s_book) - 1U);
  prv_complete(0);
  prv_expect("connected(0,l2cap);sync(0,2,3,0);");
  pbl_test_assert_eq(prv_files(), 1);
  prv_disconnected();
  prv_expect("disconnected;");
}

static const char s_other_book[] =
    "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Cid\r\nTEL:700\r\nEND:VCARD\r\n";

PBL_TEST(phonebook, two_peers_each_have_their_copy) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];
  unsigned int writes;

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");
  prv_disconnected();
  prv_link_down();
  prv_expect("disconnected;");
  prv_connect_and_sync(s_other, 4U, s_other_book);
  prv_expect("sync(0,1,1,0);");
  pbl_test_assert_eq(prv_numbers(), 1);
  pbl_test_assert_eq(prv_files(), 2);
  pbl_test_assert_eq(s_creates, 2);
  writes = s_writes;

  /* A contact is that of its peer */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_other, "600111222", name, sizeof(name), false),
                     -ENOENT);
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_other, "700", name, sizeof(name), false), 0);
  pbl_test_assert_str_eq(name, "Cid");
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_peer, "700", name, sizeof(name), false), -ENOENT);
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_peer, "600111222", name, sizeof(name), false), 0);
  pbl_test_assert_str_eq(name, "Ann Lee");
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_third, "700", name, sizeof(name), false), -ENOENT);

  /* Or of any, without one */
  pbl_test_assert_eq(prv_lookup("700", name), 0);
  pbl_test_assert_eq(prv_lookup("600111222", name), 0);

  /* One after the other, again and again, with nothing changed: nothing is written */
  for (unsigned int i = 0U; i < 3U; i++) {
    prv_disconnected();
    prv_link_down();
    prv_connected(s_peer);
    prv_complete_size(3U);
    prv_expect("disconnected;connected(0,l2cap);up_to_date(3);");

    prv_disconnected();
    prv_link_down();
    prv_connected(s_other);
    prv_complete_size(4U);
    prv_expect("disconnected;connected(0,l2cap);up_to_date(1);");
  }
  pbl_test_assert_eq(s_creates, 2);
  pbl_test_assert_eq(s_writes, writes);

  /* Also after a restart */
  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_peer, "600111222", name, sizeof(name), false), 0);
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_other, "700", name, sizeof(name), false), 0);
}

PBL_TEST(phonebook, only_the_peer_of_a_contact_is_asked_for_it) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connect_and_sync(s_other, 4U, s_other_book);
  prv_expect("sync(0,1,1,0);");
  s_request = REQUEST_NONE;

  /* A call on another peer than the one that is served */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_peer, "700", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_expect("lookup(0,700,-,local);");

  pbl_test_assert_eq(pbl_bt_phonebook_lookup(s_other, "555123", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  prv_expect_request(REQUEST_LISTING, "telecom/pb");
  pbl_test_assert_eq(s_busy, 1);
  prv_complete(BLE_HS_ENOENT);
  prv_expect("lookup(0,555123,-,remote);");
  pbl_test_assert_eq(s_busy, 0);
}

PBL_TEST(phonebook, the_copy_of_a_peer_is_removed) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_disconnected();
  prv_link_down();
  s_log[0] = '\0';
  prv_connect_and_sync(s_other, 4U, s_other_book);
  pbl_test_assert_eq(prv_files(), 2);

  pbl_test_assert_eq(pbl_bt_phonebook_clear(s_peer), 0);
  pbl_test_assert_eq(prv_files(), 1);
  pbl_test_assert_eq(prv_lookup("600111222", name), -ENOENT);
  pbl_test_assert_eq(prv_lookup("700", name), 0);
  pbl_test_assert_eq(pbl_bt_phonebook_clear(s_peer), 0);

  /* That of a peer the link could not authenticate stays */
  prv_link_of(OTHER_HANDLE, PBL_BT_LINK_EVENT_UNTRUSTED, s_other);
  pbl_test_assert_eq(prv_files(), 1);
  pbl_test_assert_eq(prv_lookup("700", name), 0);
  pbl_test_assert_eq(pbl_bt_phonebook_clear(s_other), 0);
  pbl_test_assert_eq(prv_files(), 0);
  pbl_test_assert_eq(prv_lookup("700", name), -ENOENT);
  pbl_test_assert_eq(prv_numbers(), 0);

  /* All of them, and what is being copied with them */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(4U);
  prv_data(s_other_book, 20U);
  pbl_test_assert_eq(prv_files(), 1);
  s_log[0] = '\0';
  pbl_test_assert_eq(pbl_bt_phonebook_clear(nullptr), 0);
  pbl_test_assert_eq(prv_files(), 0);
  prv_expect_request(REQUEST_ABORT, "");
  prv_complete(BLE_HS_EPREEMPTED);
  prv_expect_status("sync(%d,0,0,0);", BLE_HS_EPREEMPTED);
  pbl_test_assert_eq(prv_files(), 0);
}

PBL_TEST(phonebook, sync_asked_for_copies_what_changed) {
  static const char changed[] =
      "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ann Lee\r\nTEL:600111222\r\n"
      "END:VCARD\r\nBEGIN:VCARD\r\nVERSION:3.0\r\nFN:Dan\r\nTEL:800\r\n"
      "END:VCARD\r\n";

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");

  /* The same contacts: they are read, and the copy stays as it is */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_complete_size(3U);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(s_pull_params.max_list_count, BLE_BR_PBAP_PCE_LIST_COUNT_ALL);
  prv_data(s_book, sizeof(s_book) - 1U);
  prv_complete(0);
  prv_expect("up_to_date(3);");
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  /* As many contacts, but not the same: they are read, then copied */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(3U);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_data(changed, sizeof(changed) - 1U);
  prv_complete(0);
  prv_expect("");
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(s_pull_params.max_list_count, BLE_BR_PBAP_PCE_LIST_COUNT_ALL);
  prv_data(changed, sizeof(changed) - 1U);
  prv_complete(0);
  prv_expect("sync(0,2,2,0);");
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "800", nullptr, 0U, false), 0);
  pbl_test_assert_eq(prv_files(), 1);

  /* The check ends with the connection */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(3U);
  prv_disconnected();
  prv_expect_status("sync(%d,0,2,0);disconnected;", BLE_HS_ENOTCONN);
}

PBL_TEST(phonebook, a_sync_cut_short_leaves_nothing) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_data(s_book, 95U);
  prv_disconnected();
  prv_expect_status("connected(0,l2cap);disconnected;sync(%d,0,0,0);", BLE_HS_ENOTCONN);
  pbl_test_assert_eq(s_busy, 0);

  pbl_test_assert_eq(prv_lookup("600111222", name), -ENOENT);
  pbl_test_assert_eq(prv_numbers(), 0);
  pbl_test_assert_eq(prv_files(), 0);

  /* It is copied at the next connection */
  prv_connected(s_peer);
  prv_complete_size(3U);
  pbl_test_assert_eq(s_pull_params.max_list_count, BLE_BR_PBAP_PCE_LIST_COUNT_ALL);
}

PBL_TEST(phonebook, a_sync_cut_short_keeps_the_copy_there_was) {
  static const char changed[] =
      "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Dan\r\nTEL:800\r\nEND:VCARD\r\nBEGIN:VCARD\r\nFN:Eve\r\n";
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");

  /* By the peer, by the connection, and by a pause, each with some of the new contacts in */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(4U);
  prv_data(changed, sizeof(changed) - 1U);
  pbl_test_assert_eq(prv_files(), 2);
  pbl_test_assert_eq(prv_lookup("600111222", name), 0);
  pbl_test_assert_eq(prv_lookup("800", name), -ENOENT);
  prv_complete(BLE_HS_EPREEMPTED);
  prv_expect_status("sync(%d,0,3,0);", BLE_HS_EPREEMPTED);
  pbl_test_assert_eq(prv_files(), 1);

  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(4U);
  prv_data(changed, sizeof(changed) - 1U);
  pbl_bt_phonebook_pause(true);
  prv_host();
  prv_complete(BLE_HS_EPREEMPTED);
  prv_expect("");
  pbl_test_assert_eq(prv_files(), 1);
  pbl_test_assert_eq(s_busy, 0);
  pbl_bt_phonebook_pause(false);
  prv_host();
  prv_complete_size(4U);
  prv_data(changed, sizeof(changed) - 1U);
  prv_disconnected();
  prv_expect_status("disconnected;sync(%d,0,3,0);", BLE_HS_ENOTCONN);

  pbl_test_assert_eq(prv_files(), 1);
  pbl_test_assert_eq(prv_numbers(), 3);
  pbl_test_assert_eq(prv_lookup("600111222", name), 0);
  pbl_test_assert_str_eq(name, "Ann Lee");
  pbl_test_assert_eq(prv_lookup("800", name), -ENOENT);

  /* Which is still the one of the peer as it was */
  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_expect("connected(0,l2cap);up_to_date(3);");
}

PBL_TEST(phonebook, a_copy_that_is_not_whole_is_ignored) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];
  struct file *copy;

  /* The power went during a sync that replaces a copy: the copy is as it was */
  prv_connect_and_sync(s_peer, 3U, s_book);
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(4U);
  prv_data(s_other_book, sizeof(s_other_book) - 1U);
  pbl_test_assert_eq(prv_files(), 2);

  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  s_busy = 0;
  prv_disconnected();
  prv_link_down();
  pbl_test_assert_eq(prv_files(), 1);
  pbl_test_assert_eq(prv_numbers(), 3);
  pbl_test_assert_eq(prv_lookup("600111222", name), 0);
  pbl_test_assert_eq(prv_lookup("700", name), -ENOENT);

  /* It went before the last byte of the only copy there is was written */
  copy = s_files[0].exists ? &s_files[0] : &s_files[1];
  pbl_test_assert(copy->data[COMPLETE_OFFSET] != 0xffU);
  copy->data[COMPLETE_OFFSET] = 0xffU;
  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  pbl_test_assert_eq(prv_files(), 0);
  pbl_test_assert_eq(prv_numbers(), 0);
  pbl_test_assert_eq(prv_lookup("600111222", name), -ENOENT);

  /* It went once the new copy was whole, before the one it replaces was removed */
  s_log[0] = '\0';
  prv_connect_and_sync(s_peer, 3U, s_book);
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(4U);
  prv_data(s_other_book, sizeof(s_other_book) - 1U);
  copy = s_files[0].open ? &s_files[1] : &s_files[0];
  prv_complete(0);
  pbl_test_assert_eq(prv_files(), 1);
  copy->exists = true;
  pbl_test_assert_eq(pbl_bt_phonebook_init(prv_event, s_log), 0);
  pbl_test_assert_eq(prv_files(), 1);
  pbl_test_assert(!copy->exists);
  pbl_test_assert_eq(prv_numbers(), 1);
  pbl_test_assert_eq(prv_lookup("700", name), 0);
  pbl_test_assert_eq(prv_lookup("600111222", name), -ENOENT);
}

PBL_TEST(phonebook, a_sync_the_peer_fails) {
  prv_connected(s_peer);
  prv_complete(BLE_HS_EAGAIN);
  prv_expect_status("connected(0,l2cap);sync(%d,0,0,0);", BLE_HS_EAGAIN);
  pbl_test_assert_eq(s_requests, 2);

  /* Refused when asked for all of it */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  s_request_rc = BLE_HS_EBUSY;
  prv_complete_size(3U);
  s_request_rc = 0;
  prv_expect_status("sync(%d,0,0,0);", BLE_HS_EBUSY);

  /* Cut while it comes */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(3U);
  prv_data(s_book, 95U);
  prv_complete(BLE_HS_EPREEMPTED);
  prv_expect_status("sync(%d,0,0,0);", BLE_HS_EPREEMPTED);
  pbl_test_assert_eq(prv_numbers(), 0);

  /* The peer cannot be asked how many it has, or goes while it is */
  s_request_rc = BLE_HS_EBUSY;
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  s_request_rc = 0;
  prv_expect_status("sync(%d,0,0,0);", BLE_HS_EBUSY);
  pbl_test_assert_eq(s_busy, 0);

  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  pbl_test_assert_eq(s_busy, 1);
  prv_disconnected();
  prv_expect_status("sync(%d,0,0,0);disconnected;", BLE_HS_ENOTCONN);
  pbl_test_assert_eq(s_busy, 0);
}

PBL_TEST(phonebook, syncs_wait_while_paused) {
  struct pbl_bt_phonebook_status status;

  pbl_bt_phonebook_pause(true);
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(status.paused);

  /* Not the one of the connection */
  prv_connected(s_peer);
  prv_expect("connected(0,l2cap);");
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  /* Nor one asked for */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  /* Other questions go on */
  pbl_test_assert_eq(pbl_bt_phonebook_entries("mch"), 0);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/mch.vcf");
  prv_complete_size(5U);
  prv_expect("entries(0,5);");
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  pbl_bt_phonebook_pause(false);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_complete_size(3U);
  prv_data(s_book, sizeof(s_book) - 1U);
  prv_complete(0);
  prv_expect("sync(0,2,3,0);");
}

PBL_TEST(phonebook, a_pause_stops_the_sync_under_way) {
  struct pbl_bt_phonebook_status status;

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");

  /* While the contacts come */
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(4U);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_data(s_book, 95U);
  pbl_bt_phonebook_pause(true);
  prv_host();
  prv_expect_request(REQUEST_ABORT, "");
  prv_complete(BLE_HS_EPREEMPTED);
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(!status.syncing);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_expect("");

  /* Done again from the start, once they go on */
  pbl_bt_phonebook_pause(false);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(s_pull_params.max_list_count, 0);

  /* While the peer is asked how many it has, and it answers all the same */
  pbl_bt_phonebook_pause(true);
  prv_host();
  prv_expect_request(REQUEST_ABORT, "");
  prv_complete_size(4U);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_expect("");

  /* Let go on before the peer answers: the answer is not taken as a failure */
  pbl_bt_phonebook_pause(false);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_bt_phonebook_pause(true);
  prv_host();
  prv_expect_request(REQUEST_ABORT, "");
  pbl_bt_phonebook_pause(false);
  prv_host();
  prv_complete(BLE_HS_EPREEMPTED);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_complete_size(4U);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_data(s_book, sizeof(s_book) - 1U);
  prv_complete(0);
  prv_expect("sync(0,2,3,0);");
}

static void prv_search(const char *listing, const char *log) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "555123", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  prv_expect_request(REQUEST_LISTING, "telecom/pb");
  pbl_test_assert_str_eq(s_request_search, "555123");

  /* In two pieces, cut anywhere */
  for (size_t cut = 0U; cut <= strlen(listing); cut++) {
    if (cut != 0U) {
      pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "555123", name, sizeof(name), true),
                         -EINPROGRESS);
      prv_host();
    }
    prv_data(listing, cut);
    prv_data(&listing[cut], strlen(listing) - cut);
    prv_complete(0);
    prv_expect(log);
  }
}

PBL_TEST(phonebook, lookup_asks_the_peer) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");

  /* The copy answers at once, and the peer is not asked */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "600111222", name, sizeof(name), true), 0);
  pbl_test_assert_str_eq(name, "Ann Lee");
  pbl_test_assert_ptr_eq(s_pending, nullptr);

  prv_search(
      "<?xml version=\"1.0\"?><vCard-listing version=\"1.0\">"
      "<card handle=\"12.vcf\" name=\"Doe;John\"/></vCard-listing>",
      "lookup(0,555123,John Doe,remote);");
  prv_search("<vCard-listing><card handle = '1.vcf' name = 'Roe'/></vCard-listing>",
             "lookup(0,555123,Roe,remote);");
  prv_search("<vCard-listing><card handle=\"1.vcf\"/></vCard-listing>",
             "lookup(0,555123,-,remote);");
  prv_search("<vCard-listing version=\"1.0\"></vCard-listing>", "lookup(0,555123,-,remote);");

  /* As long a start as peers send, an attribute that only looks like the name, a second entry */
  prv_search(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<!DOCTYPE vcard-listing SYSTEM "
      "\"vcard-listing.dtd\">\r\n<vCard-listing version=\"1.0\">\r\n"
      "<card handle=\"name=x.vcf\" surname=\"No\" name=\"Doe;Jane;;;\"/>\r\n"
      "<card handle=\"2.vcf\" name=\"Roe;Richard\"/>\r\n</vCard-listing>",
      "lookup(0,555123,Jane Doe,remote);");
  prv_search("<vCard-listing><cards/><card name=\"Poe\" handle=\"1.vcf\"/></vCard-listing>",
             "lookup(0,555123,Poe,remote);");
  prv_search("<vCard-listing><card handle=\"1.vcf\" name=\"\"/></vCard-listing>",
             "lookup(0,555123,-,remote);");

  /* What the listing codes for its own sake is undone */
  prv_search(
      "<vCard-listing><card handle=\"1.vcf\" name=\"AT&amp;T &lt;&quot;a&apos;&gt; &x\"/>"
      "</vCard-listing>",
      "lookup(0,555123,AT&T <\"a'> &x,remote);");

  /* A name too long for what is kept of the listing, also where it is cut inside a code */
  prv_search(
      "<vCard-listing><card handle=\"1.vcf\" name=\"Abcdefghijklmnopqrstuvwxyz Abcdefghijklmnopq"
      "rstuvwxyz Abcdefghijklmnopqrstuvwxyz Abcdefghijklmnopqrstuvwxyz Abcdefghijklmnopqrstuvw"
      "xyz Abcdefghijklmnopqrstuvwxyz Abcdefghijklmnopqrstuvwxyz;Zed\"/></vCard-listing>",
      "lookup(0,555123,Abcdefghijklmnopqrstuvwxyz Abcdefghijklm,remote);");
  prv_search(
      "<vCard-listing><card handle=\"1.vcf\" name=\";;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;"
      ";;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;"
      ";;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;&amp;\"/></vCard-listing>",
      "lookup(0,555123,-,remote);");
  prv_search(
      "<vCard-listing><card handle=\"1.vcf\" name=\"Ann;aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa&amp;\"/></vCard-listing>",
      "lookup(0,555123,aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa,remote);");

  /* Some peers say so when nothing matches */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "555123", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  prv_complete(BLE_HS_ENOENT);
  prv_expect("lookup(0,555123,-,remote);");

  /* The peer fails */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "555123", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  prv_complete(BLE_HS_EAGAIN);
  prv_expect_status("lookup(%d,555123,-,remote);", BLE_HS_EAGAIN);

  /* The peer goes meanwhile */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "555123", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  prv_disconnected();
  prv_expect_status("lookup(%d,555123,-,remote);disconnected;", BLE_HS_ENOTCONN);

  /* No peer to ask */
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "555123", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  prv_expect("lookup(0,555123,-,local);");
}

PBL_TEST(phonebook, lookup_waits_for_a_sync_that_may_bring_it) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_expect("connected(0,l2cap);");
  s_request = REQUEST_NONE;

  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "600111222", name, sizeof(name), true),
                     -EINPROGRESS);
  prv_host();
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  prv_data(s_book, sizeof(s_book) - 1U);
  prv_complete(0);
  prv_expect("sync(0,2,3,0);lookup(0,600111222,Ann Lee,local);");
  pbl_test_assert_eq(s_request, REQUEST_NONE);
}

PBL_TEST(phonebook, entries_of_a_phone_book) {
  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");

  pbl_test_assert_eq(pbl_bt_phonebook_entries("ich"), 0);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/ich.vcf");
  pbl_test_assert_eq(s_pull_params.max_list_count, 0);
  prv_complete_size(42U);
  prv_expect("entries(0,42);");

  pbl_test_assert_eq(pbl_bt_phonebook_entries("pb"), 0);
  prv_host();
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_complete(BLE_HS_ENOENT);
  prv_expect_status("entries(%d,0);", BLE_HS_ENOENT);

  /* Refused at once */
  s_request_rc = BLE_HS_EBUSY;
  pbl_test_assert_eq(pbl_bt_phonebook_entries("pb"), 0);
  prv_host();
  s_request_rc = 0;
  prv_expect_status("entries(%d,0);", BLE_HS_EBUSY);
}

PBL_TEST(phonebook, more_numbers_than_fit) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];
  char card[128];
  unsigned int contacts, numbers, left_out;
  int status;

  prv_connected(s_peer);
  prv_complete_size(3000U);
  for (unsigned int i = 0U; i < 3000U; i++) {
    const int len = snprintf(
        card, sizeof(card),
        "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Contact Number %04u\r\nTEL:+34 6%08u\r\nEND:VCARD\r\n", i,
        i);

    prv_data(card, (size_t)len);
  }
  prv_complete(0);

  /* The ones that fit are the phone book as far as the copy goes: it still counts as whole */
  pbl_test_assert_eq(sscanf(s_log, "connected(0,l2cap);sync(%d,%u,%u,%u);", &status, &contacts,
                            &numbers, &left_out),
                     4);
  pbl_test_assert_eq(status, 0);
  pbl_test_assert(numbers > 500U);
  pbl_test_assert(numbers < 3000U);
  pbl_test_assert_eq(contacts, numbers);
  pbl_test_assert_eq(numbers + left_out, 3000);
  pbl_test_assert_eq(prv_numbers(), numbers);
  /* Written a piece at a time, not a number at a time, and read through once to find one */
  pbl_test_assert(s_writes < 200U);
  pbl_test_assert_eq(s_reads, 0);

  pbl_test_assert_eq(prv_lookup("600000000", name), 0);
  pbl_test_assert_str_eq(name, "Contact Number 0000");
  pbl_test_assert(s_reads < 200U);
  pbl_test_assert_eq(prv_lookup("600002999", name), -ENOENT);
  pbl_test_assert(s_reads < 400U);

  prv_disconnected();
  s_log[0] = '\0';
  prv_connected(s_peer);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  prv_complete_size(3000U);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
}

PBL_TEST(phonebook, disconnect) {
  prv_connect_and_sync(s_peer, 3U, s_book);
  s_request = REQUEST_NONE;

  pbl_test_assert_eq(pbl_bt_phonebook_disconnect(), 0);
  prv_expect_request(REQUEST_DISCONNECT, "");
  s_request_rc = BLE_HS_EBUSY;
  pbl_test_assert_eq(pbl_bt_phonebook_disconnect(), -EIO);
}

PBL_TEST(phonebook, numbers_that_share_their_end_are_not_the_same) {
  static const char book[] =
      "BEGIN:VCARD\r\nFN:New York\r\nTEL:(212) 555-1234\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nFN:Chicago\r\nTEL:+1 (312) 555-1234\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nFN:Balance\r\nTEL:*100#\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nFN:Voicemail\r\nTEL:100\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nFN:Desk\r\nTEL:911222333W55\r\nTEL:911222333p56\r\nEND:VCARD\r\n";
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connect_and_sync(s_peer, 5U, book);
  prv_expect("sync(0,5,5,0);");

  pbl_test_assert_eq(prv_lookup("2125551234", name), 0);
  pbl_test_assert_str_eq(name, "New York");
  pbl_test_assert_eq(prv_lookup("+12125551234", name), 0);
  pbl_test_assert_str_eq(name, "New York");
  pbl_test_assert_eq(prv_lookup("3125551234", name), 0);
  pbl_test_assert_str_eq(name, "Chicago");
  pbl_test_assert_eq(prv_lookup("13125551234", name), 0);
  pbl_test_assert_str_eq(name, "Chicago");
  pbl_test_assert_eq(prv_lookup("4155551234", name), -ENOENT);
  pbl_test_assert_eq(prv_lookup("5551234", name), -ENOENT);

  pbl_test_assert_eq(prv_lookup("*100#", name), 0);
  pbl_test_assert_str_eq(name, "Balance");
  pbl_test_assert_eq(prv_lookup("100", name), 0);
  pbl_test_assert_str_eq(name, "Voicemail");
  pbl_test_assert_eq(prv_lookup("#100#", name), -ENOENT);

  pbl_test_assert_eq(prv_lookup("+34 911 222 333", name), 0);
  pbl_test_assert_str_eq(name, "Desk");
}

PBL_TEST(phonebook, nothing_to_look_up_without_a_digit) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_expect("sync(0,2,3,0);");

  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "", name, sizeof(name), true), -ENOENT);
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "unknown", name, sizeof(name), true),
                     -ENOENT);
  pbl_test_assert_eq(pbl_bt_phonebook_lookup(nullptr, "+", name, sizeof(name), true), -ENOENT);
  pbl_test_assert_ptr_eq(s_pending, nullptr);
  prv_expect("");
}

PBL_TEST(phonebook, a_peer_that_refuses_is_asked_again_a_few_times) {
  /* While its user is asked, as the first time over a link the peer asked for */
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  prv_expect_request(REQUEST_CONNECT, "");
  pbl_test_assert(!prv_time_passes());

  for (unsigned int i = 0U; i < 5U; i++) {
    prv_refused(BLE_HS_EAUTHOR);
    prv_expect_status("connected(%d,rfcomm);", BLE_HS_EAUTHOR);
    pbl_test_assert_eq(s_request, REQUEST_NONE);
    pbl_test_assert(prv_time_passes());
    prv_expect_request(REQUEST_CONNECT, "");
  }
  prv_refused(BLE_HS_EAUTHOR);
  pbl_test_assert(!prv_time_passes());
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  /* From the start over the next link, also when the host refuses, until the peer allows it */
  prv_link_down();
  s_log[0] = '\0';
  s_request_rc = BLE_HS_EBUSY;
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  prv_expect_status("connected(%d,rfcomm);", BLE_HS_EBUSY);
  s_request_rc = 0;
  s_request = REQUEST_NONE;
  pbl_test_assert(prv_time_passes());
  prv_expect_request(REQUEST_CONNECT, "");
  prv_refused(BLE_HS_EAUTHOR);
  pbl_test_assert(s_work_due);

  prv_link(PBL_BT_LINK_EVENT_SERVICES, s_peer);
  prv_expect_request(REQUEST_CONNECT, "");
  prv_refused(0);
  pbl_test_assert(!prv_time_passes());

  /* Not once the link is gone */
  prv_disconnected();
  prv_link_down();
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  prv_refused(BLE_HS_EAUTHOR);
  prv_link_down();
  s_request = REQUEST_NONE;
  pbl_test_assert(!prv_time_passes());
  pbl_test_assert_eq(s_request, REQUEST_NONE);
}

PBL_TEST(phonebook, a_peer_that_was_there_is_served_once_the_other_is_gone) {
  const struct ble_br_pbap_pce_event connected = {
    .type = BLE_BR_PBAP_PCE_EVENT_CONNECT,
    .conn_handle = OTHER_HANDLE,
  };
  struct pbl_bt_phonebook_status status;

  prv_connect_and_sync(s_peer, 3U, s_book);
  prv_link_of(OTHER_HANDLE, PBL_BT_LINK_EVENT_ENCRYPTED, s_other);
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  /* The link goes, then the phone book that was over it */
  prv_link_down();
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_disconnected();
  prv_expect_request(REQUEST_CONNECT, "");
  pbl_test_assert_eq(s_request_handle, OTHER_HANDLE);
  prv_pbap(&connected);
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(s_request_handle, OTHER_HANDLE);
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(status.peer);
  pbl_test_assert_mem_eq(status.addr, s_other, sizeof(s_other));
  pbl_test_assert_eq(s_busy, 1);
  pbl_test_assert_mem_eq(s_busy_peer, s_other, sizeof(s_other));

  /* The other way around: the phone book first */
  prv_link(PBL_BT_LINK_EVENT_ENCRYPTED, s_peer);
  s_request = REQUEST_NONE;
  prv_pbap(&(struct ble_br_pbap_pce_event){
    .type = BLE_BR_PBAP_PCE_EVENT_DISCONNECT,
    .conn_handle = OTHER_HANDLE,
  });
  pbl_test_assert_eq(s_busy, 0);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
  prv_link_of(OTHER_HANDLE, PBL_BT_LINK_EVENT_DOWN, nullptr);
  prv_expect_request(REQUEST_CONNECT, "");
  pbl_test_assert_eq(s_request_handle, CONN_HANDLE);

  /* Nobody left */
  prv_link_down();
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(!status.peer);
  pbl_test_assert_eq(s_request, REQUEST_NONE);
}

PBL_TEST(phonebook, the_copy_is_written_off_the_host_thread_a_piece_at_a_time) {
  struct pbl_bt_phonebook_status status;

  s_store_work_held = true;
  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_expect("connected(0,l2cap);");

  /* The peer is not asked for more until the piece is written */
  prv_data(s_book, 95U);
  pbl_test_assert_eq(s_creates, 0);
  pbl_test_assert_eq(s_writes, 0);
  pbl_test_assert(s_piece_waits);
  prv_store_runs();
  pbl_test_assert_eq(s_creates, 1);
  pbl_test_assert(!s_piece_waits);
  pbl_test_assert_eq(s_nexts, 1);

  prv_data(&s_book[95], strlen(s_book) - 95U);
  pbl_test_assert(s_piece_waits);
  prv_store_runs();
  pbl_test_assert_eq(s_nexts, 2);

  /* Nor is the sync told until the copy is whole */
  prv_complete(0);
  prv_expect("");
  pbl_bt_phonebook_get_status(&status);
  pbl_test_assert(status.syncing);
  pbl_test_assert_eq(s_busy, 1);
  s_request = REQUEST_NONE;
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  /* What was asked for meanwhile follows */
  prv_store_runs();
  prv_expect("sync(0,2,3,0);");
  prv_expect_request(REQUEST_PULL, "telecom/pb.vcf");
  pbl_test_assert_eq(prv_numbers(), 3);
}

PBL_TEST(phonebook, a_piece_being_written_as_the_peer_goes_is_dropped_with_the_copy) {
  s_store_work_held = true;
  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_data(s_book, 95U);
  prv_disconnected();
  prv_expect("connected(0,l2cap);disconnected;");
  pbl_test_assert_eq(s_busy, 0);

  prv_store_runs();
  prv_expect_status("sync(%d,0,0,0);", BLE_HS_ENOTCONN);
  pbl_test_assert_eq(prv_files(), 0);
  pbl_test_assert(!s_files[0].open);
}

PBL_TEST(phonebook, a_copy_removed_as_it_ends_is_not_kept) {
  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_data(s_book, strlen(s_book));
  s_store_work_held = true;
  prv_complete(0);
  s_log[0] = '\0';

  pbl_test_assert_eq(pbl_bt_phonebook_clear(s_peer), 0);
  prv_store_runs();
  prv_expect_status("sync(%d,0,0,0);", BLE_HS_EPREEMPTED);
  pbl_test_assert_eq(prv_files(), 0);
  pbl_test_assert_eq(prv_numbers(), 0);
}

PBL_TEST(phonebook, a_peer_that_does_not_wait_for_its_pieces_to_be_taken_is_stopped) {
  prv_connected(s_peer);
  prv_complete_size(3U);
  s_request = REQUEST_NONE;
  s_store_work_held = true;
  prv_data(s_book, 95U);
  pbl_test_assert_eq(s_request, REQUEST_NONE);

  s_piece_waits = false;
  prv_data(&s_book[95], strlen(s_book) - 95U);
  prv_expect_request(REQUEST_ABORT, "");
  prv_complete(BLE_HS_EPREEMPTED);
  prv_store_runs();
  prv_expect_status("connected(0,l2cap);sync(%d,0,0,0);", BLE_HS_EPREEMPTED);
  pbl_test_assert_eq(prv_files(), 0);
}

PBL_TEST(phonebook, a_copy_there_is_no_room_for_stops_the_peer) {
  s_create_ret = -ENOSPC;
  prv_connected(s_peer);
  prv_complete_size(3U);
  prv_expect_request(REQUEST_ABORT, "");

  prv_data(s_book, 95U);
  pbl_test_assert(!s_piece_waits);
  prv_complete(BLE_HS_EPREEMPTED);
  prv_expect_status("connected(0,l2cap);sync(%d,0,0,0);", BLE_HS_EPREEMPTED);
  pbl_test_assert_eq(prv_files(), 0);
}

PBL_TEST(phonebook, a_copy_that_cannot_be_written_is_dropped) {
  char card[128];

  prv_connected(s_peer);
  prv_complete_size(100U);
  s_write_ret = -EIO;
  /* Several times what is gathered before a write */
  for (unsigned int i = 0U; i < 100U; i++) {
    const int len = snprintf(
        card, sizeof(card),
        "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Contact Number %04u\r\nTEL:+34 6%08u\r\nEND:VCARD\r\n", i,
        i);

    prv_data(card, (size_t)len);
  }
  prv_complete(0);
  prv_expect_status("connected(0,l2cap);sync(%d,0,0,0);", -EIO);
  pbl_test_assert_eq(prv_files(), 0);

  /* And the next one is whole */
  s_write_ret = 0;
  pbl_test_assert_eq(pbl_bt_phonebook_sync(), 0);
  prv_host();
  prv_complete_size(3U);
  prv_data(s_book, strlen(s_book));
  prv_complete(0);
  prv_expect("sync(0,2,3,0);");
}
