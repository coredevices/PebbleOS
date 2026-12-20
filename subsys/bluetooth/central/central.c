/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/central.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_sm.h>
#include <nimble/nimble_port.h>
#include <os/os_mbuf.h>

PBL_LOG_MODULE_DEFINE(bt_central, CONFIG_BT_CENTRAL_LOG_LEVEL);

#define MAX_CONNS   CONFIG_BT_CENTRAL_MAX_CONNECTIONS
#define MAX_OPS     CONFIG_BT_CENTRAL_MAX_QUEUED_OPS
#define MAX_RECENT  4U
#define CCCD_UUID16 0x2902U

/* An operation the stack is out of buffers for is tried again this often, this many times. */
#define RETRY_MS    20U
#define MAX_RETRIES 50U
/* Notifications and reads are at most an ATT MTU, which is less. */
#define MAX_VALUE_LEN 512U

_Static_assert(MAX_CONNS < MYNEWT_VAL(BLE_MAX_CONNECTIONS),
               "The phone needs a connection besides the accessories'");

enum conn_state {
  CONN_FREE,
  /* Waits for its turn to connect. */
  CONN_QUEUED,
  CONN_CONNECTING,
  CONN_UP,
};

enum op_type {
  OP_MTU,
  OP_DISCOVER,
  OP_READ,
  OP_WRITE,
  OP_WRITE_NO_RSP,
  OP_SUBSCRIBE,
};

enum disc_stage {
  DISC_SVC,
  DISC_CHRS,
  DISC_DSCS,
};

struct disc {
  enum disc_stage stage;
  uint16_t svc_start;
  uint16_t svc_end;
  /* The characteristic whose descriptors are being found. */
  uint8_t dsc_chr;
  uint8_t num_chrs;
  ble_uuid_any_t svc_uuid;
  ble_uuid_any_t chr_uuids[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS];
  struct pbl_bt_central_chr chrs[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS];
  uint16_t chr_defs[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS];
  uint16_t chr_ends[PBL_BT_CENTRAL_MAX_DISCOVER_CHRS];
  /* Definition handle of the characteristic found last, of any UUID. */
  uint16_t last_def;
};

struct op {
  struct op *next;
  enum op_type type;
  uint16_t handle;
  uint16_t value;
  uint16_t len;
  uint8_t retries;
  struct disc *disc;
  uint8_t data[];
};

struct conn {
  enum conn_state state;
  struct pbl_bt_central_client *client;
  uint32_t id;
  /* Order of the requests to connect. */
  uint32_t seq;
  uint16_t handle;
  ble_addr_t addr;
  uint32_t timeout_ms;
  enum pbl_bt_central_conn_priority priority;
  /* The operations, the running one first. */
  struct op *ops;
  uint8_t num_ops;
  bool op_running;
  /* Waits for the stack to have buffers again. */
  bool stalled;
  /* Asked to disconnect, or to stop connecting. */
  bool closing;
  /* The stack was asked to, once. */
  bool close_sent;
};

static PBL_MUTEX_DEFINE(s_lock);
static struct conn s_conns[MAX_CONNS];
static uint32_t s_next_id;
static uint32_t s_next_seq;

static struct pbl_bt_central_client *s_scan_client;
static struct pbl_bt_central_scan_params s_scan_params;
static uint64_t s_scan_deadline;
/* Whether the stack scans for the client, or the client was told its scan stopped. */
static bool s_scanning;
static bool s_cancel_scan;
/* Accessories whose advertisements passed, whose scan responses then pass. */
static ble_addr_t s_recent[MAX_RECENT];
static uint8_t s_recent_next;

static struct ble_npl_event s_run_event;
static struct ble_npl_callout s_retry_callout;
static bool s_kicked;

/* Values handed to the clients, on the host task only. */
static uint8_t s_value_buf[MAX_VALUE_LEN];

static void prv_run_cb(struct ble_npl_event *ev);

/* Helpers */

static int prv_status(int rc) {
  if (rc == 0 || rc == BLE_HS_EDONE) {
    return 0;
  }
  if (rc > BLE_HS_ERR_ATT_BASE && rc < BLE_HS_ERR_ATT_BASE + 0x100) {
    return rc - BLE_HS_ERR_ATT_BASE;
  }
  switch (rc) {
    case BLE_HS_ENOTCONN:
      return -ENOTCONN;
    case BLE_HS_ETIMEOUT:
    case BLE_HS_ETIMEOUT_HCI:
      return -ETIMEDOUT;
    case BLE_HS_ENOMEM:
    case BLE_HS_ENOMEM_EVT:
      return -ENOMEM;
    case BLE_HS_EBUSY:
      return -EBUSY;
    case BLE_HS_EDISABLED:
      return -ENOTCONN;
    default:
      return -EIO;
  }
}

static void prv_kick(void) {
  bool post;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  post = !s_kicked;
  s_kicked = true;
  pbl_mutex_unlock(&s_lock);

  if (post) {
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_run_event);
  }
}

static void prv_emit(struct pbl_bt_central_client *client, const struct pbl_bt_central_event *ev) {
  if (client != nullptr && client->active) {
    client->fn(client, ev);
  }
}

/* s_lock must be held. */
static struct conn *prv_find(const struct pbl_bt_central_client *client, uint32_t id) {
  if (id == 0U) {
    return nullptr;
  }
  for (size_t i = 0; i < MAX_CONNS; i++) {
    if (s_conns[i].state != CONN_FREE && s_conns[i].id == id &&
        (client == nullptr || s_conns[i].client == client)) {
      return &s_conns[i];
    }
  }
  return nullptr;
}

/* s_lock must be held. */
static struct conn *prv_find_by_handle(uint16_t handle) {
  for (size_t i = 0; i < MAX_CONNS; i++) {
    if (s_conns[i].state == CONN_UP && s_conns[i].handle == handle) {
      return &s_conns[i];
    }
  }
  return nullptr;
}

static void prv_free_op(struct op *op) {
  if (op != nullptr) {
    pbl_free(op->disc);
    pbl_free(op);
  }
}

/* s_lock must be held. Takes the operations away, for them to be answered. */
static struct op *prv_take_ops(struct conn *conn) {
  struct op *ops = conn->ops;

  conn->ops = nullptr;
  conn->num_ops = 0U;
  conn->op_running = false;
  conn->stalled = false;
  return ops;
}

/* s_lock must be held. */
static void prv_free_conn(struct conn *conn) {
  struct op *ops = prv_take_ops(conn);

  while (ops != nullptr) {
    struct op *next = ops->next;
    prv_free_op(ops);
    ops = next;
  }
  *conn = (struct conn){.state = CONN_FREE, .handle = BLE_HS_CONN_HANDLE_NONE};
}

static enum pbl_bt_central_event_type prv_op_event(enum op_type type) {
  switch (type) {
    case OP_DISCOVER:
      return PBL_BT_CENTRAL_EVENT_DISCOVERED;
    case OP_READ:
      return PBL_BT_CENTRAL_EVENT_READ;
    case OP_SUBSCRIBE:
      return PBL_BT_CENTRAL_EVENT_SUBSCRIBED;
    case OP_WRITE:
    case OP_WRITE_NO_RSP:
    default:
      return PBL_BT_CENTRAL_EVENT_WRITTEN;
  }
}

/* Tells the client how an operation ended; nothing is told of the internal ones. */
static void prv_answer(struct pbl_bt_central_client *client, uint32_t id, const struct op *op,
                       int status, const uint8_t *data, uint16_t len) {
  struct pbl_bt_central_event ev = {
    .type = prv_op_event(op->type),
    .conn = id,
    .status = status,
  };

  if (op->type == OP_MTU) {
    return;
  }

  if (op->type == OP_DISCOVER) {
    ev.disc.chrs = op->disc->chrs;
    ev.disc.num_chrs = op->disc->num_chrs;
  } else {
    ev.value.handle = op->handle;
    ev.value.data = (status == 0) ? data : nullptr;
    ev.value.len = (status == 0) ? len : 0U;
  }
  prv_emit(client, &ev);
}

/* Answers the operations of a connection that goes, in their order. */
static void prv_answer_all(struct pbl_bt_central_client *client, uint32_t id, struct op *ops,
                           int status) {
  while (ops != nullptr) {
    struct op *next = ops->next;

    if (ops->type == OP_DISCOVER) {
      memset(ops->disc->chrs, 0, sizeof(ops->disc->chrs));
    }
    prv_answer(client, id, ops, status, nullptr, 0U);
    prv_free_op(ops);
    ops = next;
  }
}

/*
 * Ends the operation that runs on a connection, if it is still the one that was started, and
 * answers it. Called on the host task.
 */
static void prv_complete(uint16_t handle, enum op_type type, int status, const uint8_t *data,
                         uint16_t len) {
  struct pbl_bt_central_client *client;
  struct conn *conn;
  struct op *op;
  uint32_t id;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn = prv_find_by_handle(handle);
  if (conn == nullptr || !conn->op_running || conn->ops == nullptr || conn->ops->type != type) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  op = conn->ops;
  conn->ops = op->next;
  conn->num_ops--;
  conn->op_running = false;
  client = conn->client;
  id = conn->id;
  pbl_mutex_unlock(&s_lock);

  prv_answer(client, id, op, status, data, len);
  prv_free_op(op);
  prv_kick();
}

/* The operation that runs on a connection, if it is of that type; s_lock must be held. */
static struct op *prv_running(uint16_t handle, enum op_type type) {
  struct conn *conn = prv_find_by_handle(handle);

  if (conn == nullptr || !conn->op_running || conn->ops == nullptr || conn->ops->type != type) {
    return nullptr;
  }
  return conn->ops;
}

static void prv_conn_params(enum pbl_bt_central_conn_priority priority, uint16_t *itvl_min,
                            uint16_t *itvl_max, uint16_t *latency) {
  switch (priority) {
    case PBL_BT_CENTRAL_CONN_PRIORITY_HIGH:
      *itvl_min = BLE_GAP_CONN_ITVL_MS(30);
      *itvl_max = BLE_GAP_CONN_ITVL_MS(50);
      *latency = 0U;
      break;
    case PBL_BT_CENTRAL_CONN_PRIORITY_LOW_POWER:
      *itvl_min = BLE_GAP_CONN_ITVL_MS(300);
      *itvl_max = BLE_GAP_CONN_ITVL_MS(500);
      *latency = 2U;
      break;
    case PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED:
    default:
      *itvl_min = BLE_GAP_CONN_ITVL_MS(100);
      *itvl_max = BLE_GAP_CONN_ITVL_MS(150);
      *latency = 0U;
      break;
  }
}

/* Supervision timeout: 6 s, enough for the slowest interval with its latency. */
#define SUPERVISION_TIMEOUT BLE_GAP_SUPERVISION_TIMEOUT_MS(6000)

static int prv_update_params(uint16_t handle, enum pbl_bt_central_conn_priority priority) {
  struct ble_gap_upd_params params = {.supervision_timeout = SUPERVISION_TIMEOUT};

  prv_conn_params(priority, &params.itvl_min, &params.itvl_max, &params.latency);
  return (ble_gap_update_params(handle, &params) == 0) ? 0 : -ENOTCONN;
}

/*
 * Connections are made at the fastest interval: a slow one may miss the first events, which
 * fails the connection, and makes the MTU exchange slow. Once that is done, the connection
 * moves to the priority asked for. Called on the host task.
 */
static void prv_settle(uint16_t handle) {
  enum pbl_bt_central_conn_priority priority;
  struct conn *conn;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn = prv_find_by_handle(handle);
  if (conn == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  priority = conn->priority;
  pbl_mutex_unlock(&s_lock);

  if (priority != PBL_BT_CENTRAL_CONN_PRIORITY_HIGH) {
    (void)prv_update_params(handle, priority);
  }
}

/* Advertising data */

const uint8_t *pbl_bt_central_ad_find(const uint8_t *data, size_t len, uint8_t type,
                                      uint8_t *out_len) {
  size_t off = 0U;

  if (data == nullptr) {
    return nullptr;
  }

  while (off < len) {
    const uint8_t field_len = data[off];

    /* A zero length ends the significant part. */
    if (field_len == 0U || off + 1U + field_len > len) {
      return nullptr;
    }
    if (data[off + 1U] == type) {
      if (out_len != nullptr) {
        *out_len = field_len - 1U;
      }
      return &data[off + 2U];
    }
    off += 1U + field_len;
  }

  return nullptr;
}

/* A UUID as 128 bits, the least significant byte first. */
static void prv_uuid_to_128(const ble_uuid_t *uuid, uint8_t out[16]) {
  static const uint8_t s_base[16] = {0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
                                     0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  uint32_t value;

  switch (uuid->type) {
    case BLE_UUID_TYPE_16:
      value = BLE_UUID16(uuid)->value;
      break;
    case BLE_UUID_TYPE_32:
      value = BLE_UUID32(uuid)->value;
      break;
    default:
      memcpy(out, BLE_UUID128(uuid)->value, 16U);
      return;
  }

  memcpy(out, s_base, sizeof(s_base));
  out[12] = (uint8_t)value;
  out[13] = (uint8_t)(value >> 8);
  out[14] = (uint8_t)(value >> 16);
  out[15] = (uint8_t)(value >> 24);
}

static bool prv_uuid_eq(const ble_uuid_t *a, const ble_uuid_t *b) {
  uint8_t a128[16];
  uint8_t b128[16];

  prv_uuid_to_128(a, a128);
  prv_uuid_to_128(b, b128);
  return memcmp(a128, b128, sizeof(a128)) == 0;
}

/* Whether the advertisement lists one of the services of the filter. */
static bool prv_has_uuid(const uint8_t *data, uint8_t len,
                         const struct pbl_bt_central_scan_params *params) {
  static const struct {
    uint8_t type;
    uint8_t size;
  } s_fields[] = {
    {BLE_HS_ADV_TYPE_INCOMP_UUIDS16, 2U},   {BLE_HS_ADV_TYPE_COMP_UUIDS16, 2U},
    {BLE_HS_ADV_TYPE_INCOMP_UUIDS32, 4U},   {BLE_HS_ADV_TYPE_COMP_UUIDS32, 4U},
    {BLE_HS_ADV_TYPE_INCOMP_UUIDS128, 16U}, {BLE_HS_ADV_TYPE_COMP_UUIDS128, 16U},
  };

  for (size_t f = 0; f < PBL_ARRAY_SIZE(s_fields); f++) {
    const uint8_t *field;
    uint8_t field_len;

    field = pbl_bt_central_ad_find(data, len, s_fields[f].type, &field_len);
    if (field == nullptr) {
      continue;
    }
    for (uint8_t off = 0U; off + s_fields[f].size <= field_len; off += s_fields[f].size) {
      ble_uuid_any_t uuid;

      if (ble_uuid_init_from_buf(&uuid, &field[off], s_fields[f].size) != 0) {
        continue;
      }
      for (uint8_t i = 0U; i < params->num_uuids; i++) {
        if (prv_uuid_eq(&uuid.u, &params->uuids[i].u)) {
          return true;
        }
      }
    }
  }

  return false;
}

static bool prv_has_name(const uint8_t *data, uint8_t len, const char *prefix) {
  const size_t prefix_len = strlen(prefix);
  const uint8_t *name;
  uint8_t name_len;

  name = pbl_bt_central_ad_find(data, len, BLE_HS_ADV_TYPE_COMP_NAME, &name_len);
  if (name == nullptr) {
    name = pbl_bt_central_ad_find(data, len, BLE_HS_ADV_TYPE_INCOMP_NAME, &name_len);
  }
  return name != nullptr && name_len >= prefix_len && memcmp(name, prefix, prefix_len) == 0;
}

/* s_lock must be held. */
static bool prv_is_recent(const ble_addr_t *addr) {
  for (size_t i = 0; i < MAX_RECENT; i++) {
    if (ble_addr_cmp(&s_recent[i], addr) == 0) {
      return true;
    }
  }
  return false;
}

/* s_lock must be held. */
static bool prv_passes(const struct ble_gap_disc_desc *desc) {
  const bool scan_rsp = desc->event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
  bool passes;

  if (scan_rsp) {
    return prv_is_recent(&desc->addr);
  }

  passes = (s_scan_params.num_uuids == 0U ||
            prv_has_uuid(desc->data, desc->length_data, &s_scan_params)) &&
           (s_scan_params.name_prefix[0] == '\0' ||
            prv_has_name(desc->data, desc->length_data, s_scan_params.name_prefix));
  if (passes && !prv_is_recent(&desc->addr)) {
    s_recent[s_recent_next] = desc->addr;
    s_recent_next = (uint8_t)((s_recent_next + 1U) % MAX_RECENT);
  }
  return passes;
}

/* Scanning */

static int prv_scan_event(struct ble_gap_event *event, void *arg) {
  struct pbl_bt_central_client *client;
  struct pbl_bt_central_event ev = {0};

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  client = s_scan_client;
  if (!s_scanning || client == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return 0;
  }

  switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
      const struct ble_gap_disc_desc *desc = &event->disc;

      if (!prv_passes(desc)) {
        pbl_mutex_unlock(&s_lock);
        return 0;
      }
      pbl_mutex_unlock(&s_lock);

      ev.type = PBL_BT_CENTRAL_EVENT_SCAN_REPORT;
      ev.scan.addr = desc->addr;
      ev.scan.rssi = desc->rssi;
      ev.scan.connectable = desc->event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                            desc->event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
      ev.scan.scan_rsp = desc->event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
      ev.scan.data = desc->data;
      ev.scan.len = desc->length_data;
      prv_emit(client, &ev);
      return 0;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
      /* Its time ran out, or the host stopped: a cancelled scan is not told. */
      s_scanning = false;
      s_scan_client = nullptr;
      pbl_mutex_unlock(&s_lock);

      ev.type = PBL_BT_CENTRAL_EVENT_SCAN_STOPPED;
      ev.status = ble_hs_is_enabled() ? -ETIMEDOUT : -ENOTCONN;
      prv_emit(client, &ev);
      prv_kick();
      return 0;
    default:
      pbl_mutex_unlock(&s_lock);
      return 0;
  }
}

/* Connections */

static void prv_handle_connect(struct conn *slot, const struct ble_gap_event *event) {
  struct pbl_bt_central_client *client;
  struct pbl_bt_central_event ev = {.type = PBL_BT_CENTRAL_EVENT_CONNECTED};
  bool terminate = false;
  bool settle = false;
  uint16_t handle = event->connect.conn_handle;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (slot->state != CONN_CONNECTING) {
    pbl_mutex_unlock(&s_lock);
    /* Its client let go of it meanwhile. */
    if (event->connect.status == 0) {
      (void)ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    return;
  }

  client = slot->client;
  ev.conn = slot->id;
  if (event->connect.status != 0) {
    ev.status = slot->closing ? -ECANCELED : prv_status(event->connect.status);
    prv_free_conn(slot);
  } else {
    struct op *mtu = pbl_zalloc(sizeof(*mtu));

    slot->state = CONN_UP;
    slot->handle = handle;
    /* The MTU is the first exchange; without memory the default does. */
    if (mtu != nullptr) {
      mtu->type = OP_MTU;
      mtu->next = slot->ops;
      slot->ops = mtu;
      slot->num_ops++;
    } else {
      settle = true;
    }
    terminate = slot->closing;
    if (terminate) {
      /* Asked to stop connecting meanwhile: told as such, and nothing more. */
      ev.status = -ECANCELED;
      slot->client = nullptr;
      slot->close_sent = true;
    }
  }
  pbl_mutex_unlock(&s_lock);

  if (event->connect.status == 0) {
    PBL_LOG_INFO("Connected to accessory: handle %u", handle);
  } else {
    PBL_LOG_DBG("Connecting to accessory failed: 0x%04x", (uint16_t)event->connect.status);
  }

  if (terminate) {
    (void)ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
  } else if (settle) {
    prv_settle(handle);
  }
  prv_emit(client, &ev);
  prv_kick();
}

static void prv_handle_disconnect(const struct ble_gap_event *event) {
  struct pbl_bt_central_client *client;
  struct pbl_bt_central_event ev = {.type = PBL_BT_CENTRAL_EVENT_DISCONNECTED};
  struct conn *conn;
  struct op *ops;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn = prv_find_by_handle(event->disconnect.conn.conn_handle);
  if (conn == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  client = conn->client;
  ev.conn = conn->id;
  ev.reason = event->disconnect.reason;
  ops = prv_take_ops(conn);
  prv_free_conn(conn);
  pbl_mutex_unlock(&s_lock);

  PBL_LOG_INFO("Disconnected from accessory: handle %u, reason 0x%04x",
               event->disconnect.conn.conn_handle, (uint16_t)event->disconnect.reason);

  /* Every operation is answered, before the connection is told to be down. */
  prv_answer_all(client, ev.conn, ops, -ENOTCONN);
  prv_emit(client, &ev);
  prv_kick();
}

static void prv_handle_notify(const struct ble_gap_event *event) {
  struct pbl_bt_central_client *client;
  struct pbl_bt_central_event ev = {.type = PBL_BT_CENTRAL_EVENT_NOTIFIED};
  struct conn *conn;
  uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn = prv_find_by_handle(event->notify_rx.conn_handle);
  client = (conn != nullptr) ? conn->client : nullptr;
  ev.conn = (conn != nullptr) ? conn->id : 0U;
  pbl_mutex_unlock(&s_lock);

  if (client == nullptr) {
    return;
  }

  if (len > sizeof(s_value_buf)) {
    len = sizeof(s_value_buf);
  }
  if (os_mbuf_copydata(event->notify_rx.om, 0, len, s_value_buf) != 0) {
    return;
  }

  ev.value.handle = event->notify_rx.attr_handle;
  ev.value.indication = event->notify_rx.indication;
  ev.value.data = s_value_buf;
  ev.value.len = len;
  prv_emit(client, &ev);
}

static void prv_handle_mtu(const struct ble_gap_event *event) {
  struct pbl_bt_central_client *client;
  struct conn *conn;
  struct pbl_bt_central_event ev = {
    .type = PBL_BT_CENTRAL_EVENT_MTU,
    .mtu = event->mtu.value,
  };

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn = prv_find_by_handle(event->mtu.conn_handle);
  client = (conn != nullptr) ? conn->client : nullptr;
  ev.conn = (conn != nullptr) ? conn->id : 0U;
  pbl_mutex_unlock(&s_lock);

  prv_emit(client, &ev);
}

static int prv_conn_event(struct ble_gap_event *event, void *arg) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
      prv_handle_connect(arg, event);
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      prv_handle_disconnect(event);
      return 0;
    case BLE_GAP_EVENT_NOTIFY_RX:
      prv_handle_notify(event);
      return 0;
    case BLE_GAP_EVENT_MTU:
      prv_handle_mtu(event);
      return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
      /* Accessories are not paired with: a comparison is refused, anything else runs out. */
      PBL_LOG_WRN("Accessory asked to pair: refused");
      if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
        (void)ble_sm_inject_io(event->passkey.conn_handle, &(struct ble_sm_io){
                                                             .action = BLE_SM_IOACT_NUMCMP,
                                                             .numcmp_accept = 0,
                                                           });
      }
      return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:
    case BLE_GAP_EVENT_CONN_UPDATE_REQ:
      /* What the accessory asks for is what it needs. */
      *event->conn_update_req.self_params = *event->conn_update_req.peer_params;
      return 0;
    default:
      return 0;
  }
}

/* GATT operations */

static int prv_mtu_cb(uint16_t conn_handle, const struct ble_gatt_error *error, uint16_t mtu,
                      void *arg) {
  prv_settle(conn_handle);
  prv_complete(conn_handle, OP_MTU, prv_status(error->status), nullptr, 0U);
  return 0;
}

static int prv_attr_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                       struct ble_gatt_attr *attr, void *arg) {
  const enum op_type type = (enum op_type)(uintptr_t)arg;
  const int status = prv_status(error->status);
  uint16_t len = 0U;

  if (status == 0 && type == OP_READ && attr != nullptr && attr->om != nullptr) {
    len = OS_MBUF_PKTLEN(attr->om);
    if (len > sizeof(s_value_buf)) {
      len = sizeof(s_value_buf);
    }
    if (os_mbuf_copydata(attr->om, 0, len, s_value_buf) != 0) {
      prv_complete(conn_handle, type, -EIO, nullptr, 0U);
      return 0;
    }
  }

  prv_complete(conn_handle, type, status, s_value_buf, len);
  return 0;
}

static int prv_start_disc_stage(uint16_t handle, struct disc *disc);

/* Ends the discovery that runs on the connection. */
static void prv_end_disc(uint16_t handle, int status) {
  struct op *op;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  op = prv_running(handle, OP_DISCOVER);
  if (op != nullptr && status != 0) {
    memset(op->disc->chrs, 0, sizeof(op->disc->chrs));
  }
  pbl_mutex_unlock(&s_lock);

  prv_complete(handle, OP_DISCOVER, status, nullptr, 0U);
}

/* Goes on with the next stage of the discovery that runs, if any. */
static void prv_next_disc_stage(uint16_t handle) {
  struct disc *disc;
  struct op *op;
  int rc;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  op = prv_running(handle, OP_DISCOVER);
  disc = (op != nullptr) ? op->disc : nullptr;
  pbl_mutex_unlock(&s_lock);

  if (disc == nullptr) {
    return;
  }

  /* The discovery is the host task's alone while it runs. */
  rc = prv_start_disc_stage(handle, disc);
  if (rc != 0) {
    prv_end_disc(handle, rc);
  }
}

static int prv_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                      const struct ble_gatt_svc *service, void *arg) {
  struct disc *disc = arg;

  if (error->status == 0 && service != nullptr) {
    /* The first instance is the one. */
    if (disc->svc_start == 0U) {
      disc->svc_start = service->start_handle;
      disc->svc_end = service->end_handle;
    }
    return 0;
  }

  if (error->status != BLE_HS_EDONE) {
    prv_end_disc(conn_handle, prv_status(error->status));
  } else if (disc->svc_start == 0U) {
    prv_end_disc(conn_handle, -ENOENT);
  } else {
    disc->stage = DISC_CHRS;
    prv_next_disc_stage(conn_handle);
  }
  return 0;
}

static int prv_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                      const struct ble_gatt_chr *chr, void *arg) {
  struct disc *disc = arg;

  if (error->status == 0 && chr != nullptr) {
    /* The characteristic before this one ends where this one starts. */
    for (uint8_t i = 0U; i < disc->num_chrs; i++) {
      if (disc->chr_defs[i] == disc->last_def && disc->chr_ends[i] == 0U &&
          disc->chrs[i].val_handle != 0U) {
        disc->chr_ends[i] = chr->def_handle - 1U;
      }
    }
    disc->last_def = chr->def_handle;

    for (uint8_t i = 0U; i < disc->num_chrs; i++) {
      if (disc->chrs[i].val_handle == 0U && prv_uuid_eq(&chr->uuid.u, &disc->chr_uuids[i].u)) {
        disc->chrs[i].val_handle = chr->val_handle;
        disc->chrs[i].properties = chr->properties;
        disc->chr_defs[i] = chr->def_handle;
        break;
      }
    }
    return 0;
  }

  if (error->status != BLE_HS_EDONE) {
    prv_end_disc(conn_handle, prv_status(error->status));
    return 0;
  }

  for (uint8_t i = 0U; i < disc->num_chrs; i++) {
    if (disc->chrs[i].val_handle != 0U && disc->chr_ends[i] == 0U) {
      disc->chr_ends[i] = disc->svc_end;
    }
  }
  disc->stage = DISC_DSCS;
  disc->dsc_chr = 0U;
  prv_next_disc_stage(conn_handle);
  return 0;
}

static int prv_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                      uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg) {
  struct disc *disc = arg;
  struct pbl_bt_central_chr *chr = &disc->chrs[disc->dsc_chr];

  if (error->status == 0 && dsc != nullptr) {
    if (chr->cccd_handle == 0U &&
        ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(CCCD_UUID16)) == 0) {
      chr->cccd_handle = dsc->handle;
    }
    return 0;
  }

  if (error->status != BLE_HS_EDONE) {
    prv_end_disc(conn_handle, prv_status(error->status));
    return 0;
  }

  disc->dsc_chr++;
  prv_next_disc_stage(conn_handle);
  return 0;
}

/* Starts the stage the discovery is at; 0 if it started or was done. Called on the host task. */
static int prv_start_disc_stage(uint16_t handle, struct disc *disc) {
  switch (disc->stage) {
    case DISC_SVC:
      return prv_status(ble_gattc_disc_svc_by_uuid(handle, &disc->svc_uuid.u, prv_svc_cb, disc));
    case DISC_CHRS:
      return prv_status(
          ble_gattc_disc_all_chrs(handle, disc->svc_start, disc->svc_end, prv_chr_cb, disc));
    case DISC_DSCS:
      /* Only what can notify or indicate has a CCCD worth looking for. */
      while (disc->dsc_chr < disc->num_chrs) {
        const struct pbl_bt_central_chr *chr = &disc->chrs[disc->dsc_chr];

        if (chr->val_handle != 0U &&
            (chr->properties & (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE)) != 0U &&
            disc->chr_ends[disc->dsc_chr] > chr->val_handle) {
          return prv_status(ble_gattc_disc_all_dscs(
              handle, chr->val_handle, disc->chr_ends[disc->dsc_chr], prv_dsc_cb, disc));
        }
        disc->dsc_chr++;
      }
      prv_complete(handle, OP_DISCOVER, 0, nullptr, 0U);
      return 0;
    default:
      return -EIO;
  }
}

/* Starts an operation; 0 if it runs, or the outcome of one that is done. Called on the host task.
 */
static int prv_start_op(uint16_t handle, struct op *op) {
  switch (op->type) {
    case OP_MTU:
      return prv_status(ble_gattc_exchange_mtu(handle, prv_mtu_cb, nullptr));
    case OP_DISCOVER:
      return prv_start_disc_stage(handle, op->disc);
    case OP_READ:
      return prv_status(ble_gattc_read(handle, op->handle, prv_attr_cb, (void *)OP_READ));
    case OP_WRITE:
      return prv_status(ble_gattc_write_flat(handle, op->handle, op->data, op->len, prv_attr_cb,
                                             (void *)OP_WRITE));
    case OP_SUBSCRIBE: {
      const uint8_t value[2] = {(uint8_t)op->value, (uint8_t)(op->value >> 8)};

      return prv_status(ble_gattc_write_flat(handle, op->handle, value, sizeof(value), prv_attr_cb,
                                             (void *)OP_SUBSCRIBE));
    }
    default:
      return -EIO;
  }
}

/* Runs the next operation of a connection, if it can. Called on the host task. */
static void prv_run_ops(struct conn *slot) {
  for (;;) {
    struct pbl_bt_central_client *client;
    struct op *op;
    uint16_t handle;
    uint32_t id;
    int rc;

    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    if (slot->state != CONN_UP || slot->closing || slot->op_running || slot->stalled ||
        slot->ops == nullptr) {
      pbl_mutex_unlock(&s_lock);
      return;
    }
    op = slot->ops;
    handle = slot->handle;
    client = slot->client;
    id = slot->id;
    slot->op_running = true;
    pbl_mutex_unlock(&s_lock);

    if (op->type == OP_WRITE_NO_RSP) {
      rc = ble_gattc_write_no_rsp_flat(handle, op->handle, op->data, op->len);
      if (rc == BLE_HS_ENOMEM && ++op->retries < MAX_RETRIES) {
        /* The stack has no buffers: the write waits for some. */
        pbl_mutex_lock(&s_lock, PBL_FOREVER);
        slot->op_running = false;
        slot->stalled = true;
        pbl_mutex_unlock(&s_lock);
        ble_npl_callout_reset(&s_retry_callout, ble_npl_time_ms_to_ticks32(RETRY_MS));
        return;
      }
      prv_complete(handle, OP_WRITE_NO_RSP, prv_status(rc), nullptr, 0U);
      continue;
    }

    rc = prv_start_op(handle, op);
    if (rc != 0) {
      /* Did not start: answered here. */
      pbl_mutex_lock(&s_lock, PBL_FOREVER);
      if (slot->op_running && slot->ops == op) {
        slot->ops = op->next;
        slot->num_ops--;
        slot->op_running = false;
      } else {
        op = nullptr;
      }
      pbl_mutex_unlock(&s_lock);
      if (op != nullptr) {
        prv_answer(client, id, op, rc, nullptr, 0U);
        prv_free_op(op);
      }
    }
  }
}

static int prv_own_addr_type(uint8_t *own_addr_type) {
  return ble_hs_id_infer_auto(0, own_addr_type);
}

/* Starts the oldest connection that waits, unless one is being made. Called on the host task. */
static void prv_run_connect(void) {
  struct pbl_bt_central_client *client;
  struct conn *next = nullptr;
  struct ble_gap_conn_params params = {
    .scan_itvl = BLE_GAP_SCAN_ITVL_MS(60),
    .scan_window = BLE_GAP_SCAN_WIN_MS(30),
    .supervision_timeout = SUPERVISION_TIMEOUT,
    .min_ce_len = 0U,
    .max_ce_len = 0U,
  };
  ble_addr_t addr;
  uint32_t timeout_ms;
  uint32_t id;
  uint8_t own_addr_type;
  bool pause_scan;
  int rc;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0; i < MAX_CONNS; i++) {
    if (s_conns[i].state == CONN_CONNECTING) {
      pbl_mutex_unlock(&s_lock);
      return;
    }
    if (s_conns[i].state == CONN_QUEUED && (next == nullptr || s_conns[i].seq < next->seq)) {
      next = &s_conns[i];
    }
  }
  if (next == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  next->state = CONN_CONNECTING;
  addr = next->addr;
  timeout_ms = next->timeout_ms;
  prv_conn_params(PBL_BT_CENTRAL_CONN_PRIORITY_HIGH, &params.itvl_min, &params.itvl_max,
                  &params.latency);
  /* The stack cannot scan while it connects: the scan goes on afterwards. */
  pause_scan = s_scanning;
  s_scanning = false;
  pbl_mutex_unlock(&s_lock);

  if (pause_scan) {
    (void)ble_gap_disc_cancel();
  }

  rc = prv_own_addr_type(&own_addr_type);
  if (rc == 0) {
    rc = ble_gap_connect(own_addr_type, &addr, (int32_t)timeout_ms, &params, prv_conn_event, next);
  }
  if (rc == 0) {
    return;
  }

  PBL_LOG_WRN("Failed to connect to accessory: 0x%04x", (uint16_t)rc);
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (next->state != CONN_CONNECTING) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  client = next->client;
  id = next->id;
  prv_free_conn(next);
  pbl_mutex_unlock(&s_lock);

  prv_emit(client, &(struct pbl_bt_central_event){
                     .type = PBL_BT_CENTRAL_EVENT_CONNECTED,
                     .conn = id,
                     .status = prv_status(rc),
                   });
  prv_kick();
}

/* s_lock must be held. */
static bool prv_is_connecting(void) {
  for (size_t i = 0; i < MAX_CONNS; i++) {
    if (s_conns[i].state == CONN_CONNECTING) {
      return true;
    }
  }
  return false;
}

/* Starts, stops or resumes the scan, as asked. Called on the host task. */
static void prv_run_scan(void) {
  struct pbl_bt_central_client *client;
  struct ble_gap_disc_params params = {0};
  uint64_t now = pbl_uptime_ticks();
  uint32_t remaining_ms;
  uint8_t own_addr_type;
  bool cancel;
  int rc;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  cancel = s_cancel_scan;
  s_cancel_scan = false;
  client = s_scan_client;
  if (client == nullptr || s_scanning || prv_is_connecting()) {
    pbl_mutex_unlock(&s_lock);
    if (cancel) {
      (void)ble_gap_disc_cancel();
    }
    return;
  }

  if (now >= s_scan_deadline) {
    s_scan_client = nullptr;
    pbl_mutex_unlock(&s_lock);
    prv_emit(client, &(struct pbl_bt_central_event){
                       .type = PBL_BT_CENTRAL_EVENT_SCAN_STOPPED,
                       .status = -ETIMEDOUT,
                     });
    return;
  }

  remaining_ms = (uint32_t)(((s_scan_deadline - now) * 1000U) / PBL_TICK_HZ);
  if (remaining_ms == 0U) {
    remaining_ms = 1U;
  }
  params.passive = !s_scan_params.active;
  params.filter_duplicates = s_scan_params.filter_duplicates;
  /* A 10% duty cycle: what scanning costs is what it is on for. */
  params.itvl = BLE_GAP_SCAN_ITVL_MS(300);
  params.window = BLE_GAP_SCAN_WIN_MS(30);
  s_scanning = true;
  pbl_mutex_unlock(&s_lock);

  if (cancel) {
    (void)ble_gap_disc_cancel();
  }

  rc = prv_own_addr_type(&own_addr_type);
  if (rc == 0) {
    rc = ble_gap_disc(own_addr_type, (int32_t)remaining_ms, &params, prv_scan_event, nullptr);
  }
  if (rc == 0) {
    return;
  }

  PBL_LOG_WRN("Failed to scan: 0x%04x", (uint16_t)rc);
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_scan_client != client) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  s_scanning = false;
  s_scan_client = nullptr;
  pbl_mutex_unlock(&s_lock);

  prv_emit(client, &(struct pbl_bt_central_event){
                     .type = PBL_BT_CENTRAL_EVENT_SCAN_STOPPED,
                     .status = prv_status(rc),
                   });
}

/* Ends what was asked to end. Called on the host task. */
static void prv_run_closing(void) {
  for (size_t i = 0; i < MAX_CONNS; i++) {
    struct conn *conn = &s_conns[i];
    enum conn_state state;
    uint16_t handle;

    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    state = conn->state;
    handle = conn->handle;
    if (!conn->closing || conn->close_sent || (state != CONN_UP && state != CONN_CONNECTING)) {
      pbl_mutex_unlock(&s_lock);
      continue;
    }
    conn->close_sent = true;
    pbl_mutex_unlock(&s_lock);

    if (state == CONN_UP) {
      (void)ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
    } else {
      (void)ble_gap_conn_cancel();
    }
  }
}

static void prv_run_cb(struct ble_npl_event *ev) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_kicked = false;
  pbl_mutex_unlock(&s_lock);

  prv_run_closing();
  prv_run_connect();
  prv_run_scan();
  for (size_t i = 0; i < MAX_CONNS; i++) {
    prv_run_ops(&s_conns[i]);
  }
}

static void prv_retry_cb(struct ble_npl_event *ev) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0; i < MAX_CONNS; i++) {
    s_conns[i].stalled = false;
  }
  pbl_mutex_unlock(&s_lock);

  prv_kick();
}

/* API */

bool pbl_bt_central_is_supported(void) {
  return true;
}

void pbl_bt__central_init(void) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0; i < MAX_CONNS; i++) {
    s_conns[i] = (struct conn){.state = CONN_FREE, .handle = BLE_HS_CONN_HANDLE_NONE};
  }
  s_scan_client = nullptr;
  s_scanning = false;
  s_cancel_scan = false;
  s_kicked = false;
  memset(s_recent, 0, sizeof(s_recent));
  pbl_mutex_unlock(&s_lock);

  ble_npl_event_init(&s_run_event, prv_run_cb, nullptr);
  ble_npl_callout_init(&s_retry_callout, nimble_port_get_dflt_eventq(), prv_retry_cb, nullptr);
}

int pbl_bt_central_client_add(struct pbl_bt_central_client *client) {
  if (client == nullptr || client->fn == nullptr) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (client->active) {
    pbl_mutex_unlock(&s_lock);
    return -EALREADY;
  }
  client->active = true;
  pbl_mutex_unlock(&s_lock);

  return 0;
}

void pbl_bt_central_client_release(struct pbl_bt_central_client *client) {
  bool kick = false;

  if (client == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  client->active = false;
  if (s_scan_client == client) {
    s_scan_client = nullptr;
    s_cancel_scan = s_scanning;
    s_scanning = false;
    kick = true;
  }
  for (size_t i = 0; i < MAX_CONNS; i++) {
    struct conn *conn = &s_conns[i];

    if (conn->state == CONN_FREE || conn->client != client) {
      continue;
    }
    if (conn->state == CONN_QUEUED) {
      prv_free_conn(conn);
      continue;
    }
    /* Dropped once the stack says so; nobody is told. */
    conn->client = nullptr;
    conn->closing = true;
    kick = true;
  }
  pbl_mutex_unlock(&s_lock);

  if (kick) {
    prv_kick();
  }
}

void pbl_bt_central_client_stop(struct pbl_bt_central_client *client) {
  uint32_t ids[MAX_CONNS] = {0};
  size_t num = 0U;

  if (client == nullptr) {
    return;
  }
  (void)pbl_bt_central_scan_stop(client);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0; i < MAX_CONNS; i++) {
    if (s_conns[i].state != CONN_FREE && s_conns[i].client == client && !s_conns[i].closing) {
      ids[num++] = s_conns[i].id;
    }
  }
  pbl_mutex_unlock(&s_lock);

  for (size_t i = 0; i < num; i++) {
    (void)pbl_bt_central_disconnect(client, ids[i]);
  }
}

int pbl_bt_central_scan_start(struct pbl_bt_central_client *client,
                              const struct pbl_bt_central_scan_params *params) {
  uint32_t duration_ms;

  if (client == nullptr || params == nullptr || params->num_uuids > PBL_BT_CENTRAL_MAX_SCAN_UUIDS ||
      memchr(params->name_prefix, '\0', sizeof(params->name_prefix)) == nullptr) {
    return -EINVAL;
  }
  if (!ble_hs_is_enabled()) {
    return -ENOTCONN;
  }

  duration_ms = params->duration_ms;
  if (duration_ms == 0U || duration_ms > CONFIG_BT_CENTRAL_SCAN_MAX_DURATION_S * 1000U) {
    duration_ms = CONFIG_BT_CENTRAL_SCAN_MAX_DURATION_S * 1000U;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (!client->active) {
    pbl_mutex_unlock(&s_lock);
    return -EINVAL;
  }
  if (s_scan_client != nullptr && s_scan_client != client) {
    pbl_mutex_unlock(&s_lock);
    return -EBUSY;
  }
  /* A scan of the client is replaced: the stack scans again with the new parameters. */
  s_cancel_scan = s_cancel_scan || s_scanning;
  s_scanning = false;
  s_scan_client = client;
  s_scan_params = *params;
  s_scan_deadline = pbl_uptime_ticks() + ((uint64_t)duration_ms * PBL_TICK_HZ) / 1000U;
  memset(s_recent, 0, sizeof(s_recent));
  pbl_mutex_unlock(&s_lock);

  prv_kick();
  return 0;
}

int pbl_bt_central_scan_stop(struct pbl_bt_central_client *client) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (client == nullptr || s_scan_client != client) {
    pbl_mutex_unlock(&s_lock);
    return -EALREADY;
  }
  s_scan_client = nullptr;
  s_cancel_scan = s_cancel_scan || s_scanning;
  s_scanning = false;
  pbl_mutex_unlock(&s_lock);

  prv_emit(client, &(struct pbl_bt_central_event){
                     .type = PBL_BT_CENTRAL_EVENT_SCAN_STOPPED,
                     .status = 0,
                   });
  prv_kick();
  return 0;
}

int pbl_bt_central_connect(struct pbl_bt_central_client *client, const ble_addr_t *addr,
                           uint32_t timeout_ms, enum pbl_bt_central_conn_priority priority,
                           uint32_t *conn) {
  struct conn *slot = nullptr;

  if (client == nullptr || addr == nullptr || conn == nullptr ||
      priority > PBL_BT_CENTRAL_CONN_PRIORITY_LOW_POWER) {
    return -EINVAL;
  }
  if (!ble_hs_is_enabled()) {
    return -ENOTCONN;
  }
  if (timeout_ms == 0U || timeout_ms > CONFIG_BT_CENTRAL_CONNECT_MAX_TIMEOUT_MS) {
    timeout_ms = CONFIG_BT_CENTRAL_CONNECT_MAX_TIMEOUT_MS;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (!client->active) {
    pbl_mutex_unlock(&s_lock);
    return -EINVAL;
  }
  for (size_t i = 0; i < MAX_CONNS; i++) {
    if (s_conns[i].state == CONN_FREE) {
      if (slot == nullptr) {
        slot = &s_conns[i];
      }
    } else if (s_conns[i].client == client && ble_addr_cmp(&s_conns[i].addr, addr) == 0 &&
               !s_conns[i].closing) {
      pbl_mutex_unlock(&s_lock);
      return -EALREADY;
    }
  }
  if (slot == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return -ENOMEM;
  }

  if (++s_next_id == 0U) {
    s_next_id = 1U;
  }
  *slot = (struct conn){
    .state = CONN_QUEUED,
    .client = client,
    .id = s_next_id,
    .seq = s_next_seq++,
    .handle = BLE_HS_CONN_HANDLE_NONE,
    .addr = *addr,
    .timeout_ms = timeout_ms,
    .priority = priority,
  };
  *conn = slot->id;
  pbl_mutex_unlock(&s_lock);

  prv_kick();
  return 0;
}

int pbl_bt_central_disconnect(struct pbl_bt_central_client *client, uint32_t conn) {
  struct conn *slot;
  uint32_t id;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  slot = prv_find(client, conn);
  if (slot == nullptr || slot->closing) {
    pbl_mutex_unlock(&s_lock);
    return -ENOENT;
  }
  if (slot->state == CONN_QUEUED) {
    id = slot->id;
    prv_free_conn(slot);
    pbl_mutex_unlock(&s_lock);
    prv_emit(client, &(struct pbl_bt_central_event){
                       .type = PBL_BT_CENTRAL_EVENT_CONNECTED,
                       .conn = id,
                       .status = -ECANCELED,
                     });
    return 0;
  }
  slot->closing = true;
  pbl_mutex_unlock(&s_lock);

  prv_kick();
  return 0;
}

int pbl_bt_central_set_priority(struct pbl_bt_central_client *client, uint32_t conn,
                                enum pbl_bt_central_conn_priority priority) {
  struct conn *slot;
  uint16_t handle;

  if (priority > PBL_BT_CENTRAL_CONN_PRIORITY_LOW_POWER) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  slot = prv_find(client, conn);
  if (slot == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return -ENOENT;
  }
  slot->priority = priority;
  handle = slot->handle;
  if (slot->state != CONN_UP) {
    /* Connecting with it. */
    pbl_mutex_unlock(&s_lock);
    return (slot->state == CONN_QUEUED) ? 0 : -ENOTCONN;
  }
  pbl_mutex_unlock(&s_lock);

  return prv_update_params(handle, priority);
}

/* Queues an operation, which is the caller's again unless it returns 0. */
static int prv_push(struct pbl_bt_central_client *client, uint32_t conn, struct op *op) {
  struct conn *slot;
  struct op **tail;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  slot = prv_find(client, conn);
  if (slot == nullptr || client == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return -ENOENT;
  }
  if (slot->state != CONN_UP || slot->closing) {
    pbl_mutex_unlock(&s_lock);
    return -ENOTCONN;
  }
  /* The MTU exchange does not count: it is the connection's. */
  if (slot->num_ops - ((slot->ops != nullptr && slot->ops->type == OP_MTU) ? 1U : 0U) >= MAX_OPS) {
    pbl_mutex_unlock(&s_lock);
    return -EBUSY;
  }
  for (tail = &slot->ops; *tail != nullptr; tail = &(*tail)->next) {
  }
  op->next = nullptr;
  *tail = op;
  slot->num_ops++;
  pbl_mutex_unlock(&s_lock);

  prv_kick();
  return 0;
}

static int prv_push_or_free(struct pbl_bt_central_client *client, uint32_t conn, struct op *op) {
  int rc = prv_push(client, conn, op);

  if (rc != 0) {
    prv_free_op(op);
  }
  return rc;
}

int pbl_bt_central_discover(struct pbl_bt_central_client *client, uint32_t conn,
                            const ble_uuid_any_t *svc_uuid, const ble_uuid_any_t *chr_uuids,
                            uint8_t num_chrs) {
  struct op *op;

  if (svc_uuid == nullptr || chr_uuids == nullptr || num_chrs == 0U ||
      num_chrs > PBL_BT_CENTRAL_MAX_DISCOVER_CHRS) {
    return -EINVAL;
  }

  op = pbl_zalloc(sizeof(*op));
  if (op == nullptr) {
    return -ENOMEM;
  }
  op->disc = pbl_zalloc(sizeof(*op->disc));
  if (op->disc == nullptr) {
    pbl_free(op);
    return -ENOMEM;
  }
  op->type = OP_DISCOVER;
  op->disc->svc_uuid = *svc_uuid;
  op->disc->num_chrs = num_chrs;
  memcpy(op->disc->chr_uuids, chr_uuids, num_chrs * sizeof(chr_uuids[0]));

  return prv_push_or_free(client, conn, op);
}

int pbl_bt_central_read(struct pbl_bt_central_client *client, uint32_t conn, uint16_t handle) {
  struct op *op;

  if (handle == 0U) {
    return -EINVAL;
  }

  op = pbl_zalloc(sizeof(*op));
  if (op == nullptr) {
    return -ENOMEM;
  }
  op->type = OP_READ;
  op->handle = handle;

  return prv_push_or_free(client, conn, op);
}

int pbl_bt_central_write(struct pbl_bt_central_client *client, uint32_t conn, uint16_t handle,
                         const void *data, uint16_t len, bool with_rsp) {
  struct op *op;

  if (handle == 0U || data == nullptr || len == 0U || len > PBL_BT_CENTRAL_MAX_WRITE_LEN) {
    return -EINVAL;
  }

  /* Without a response, a value fits in one packet. */
  if (!with_rsp) {
    const uint16_t mtu = pbl_bt_central_get_mtu(client, conn);

    if (mtu == 0U) {
      return -ENOTCONN;
    }
    if (len > mtu - 3U) {
      return -EINVAL;
    }
  }

  op = pbl_zalloc(sizeof(*op) + len);
  if (op == nullptr) {
    return -ENOMEM;
  }
  op->type = with_rsp ? OP_WRITE : OP_WRITE_NO_RSP;
  op->handle = handle;
  op->len = len;
  memcpy(op->data, data, len);

  return prv_push_or_free(client, conn, op);
}

int pbl_bt_central_subscribe(struct pbl_bt_central_client *client, uint32_t conn,
                             uint16_t cccd_handle, uint16_t value) {
  struct op *op;

  if (cccd_handle == 0U ||
      (value != 0U && value != BLE_GATT_CCCD_NOTIFY && value != BLE_GATT_CCCD_INDICATE)) {
    return -EINVAL;
  }

  op = pbl_zalloc(sizeof(*op));
  if (op == nullptr) {
    return -ENOMEM;
  }
  op->type = OP_SUBSCRIBE;
  op->handle = cccd_handle;
  op->value = value;

  return prv_push_or_free(client, conn, op);
}

uint16_t pbl_bt_central_get_mtu(struct pbl_bt_central_client *client, uint32_t conn) {
  struct conn *slot;
  uint16_t handle = BLE_HS_CONN_HANDLE_NONE;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  slot = prv_find(client, conn);
  if (slot != nullptr && slot->state == CONN_UP) {
    handle = slot->handle;
  }
  pbl_mutex_unlock(&s_lock);

  return (handle == BLE_HS_CONN_HANDLE_NONE) ? 0U : ble_att_mtu(handle);
}
