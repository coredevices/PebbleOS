/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/central.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/uuid.h>

#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/ble_central.h>
#include <pebble/services/blob_db/app_db.h>

PBL_LOG_MODULE_DEFINE(service_ble_central, CONFIG_SERVICE_BLE_CENTRAL_LOG_LEVEL);

#define QUEUE_SIZE CONFIG_SERVICE_BLE_CENTRAL_QUEUE_SIZE
#define HDR        sizeof(BLECentralEventRecord)

/* What the answer to each request may take of the queue. */
#define RSV_EVENT    HDR
#define RSV_DISCOVER (HDR + BLE_DISCOVER_MAX_CHARACTERISTICS * sizeof(BLECharacteristic))
#define RSV_READ     (HDR + BLE_CENTRAL_MAX_VALUE_LEN)
/* Connected, then disconnected. */
#define RSV_CONNECT (2U * HDR)

/* A process that was told but has not taken its events by then is told again. */
#define RESIGNAL_MS 1000U

static_assert(QUEUE_SIZE >= 2U * RSV_READ, "the queue holds at least two reads");

struct ctx {
  struct pbl_bt_central_client client;
  PebbleTask task;
  bool open;
  /* Events, each a record and its data, possibly wrapping around. */
  uint8_t *buf;
  size_t head;
  size_t used;
  /* Room kept for answers still to come. */
  size_t reserved;
  bool scan_reserved;
  bool signaled;
  uint64_t signaled_at;
  uint32_t dropped;
  /* The process's app, which needs the phone's grant unless it is built in. */
  Uuid uuid;
  bool needs_grant;
  /* Bumped as the grant is withdrawn. */
  uint32_t revocations;
};

static PBL_MUTEX_DEFINE(s_lock);
static void prv_event(struct pbl_bt_central_client *client, const struct pbl_bt_central_event *ev);

/* The central may still be calling the function as a client is released: it stays set. */
#define CTX_FIELDS(_ctx, _task) .client = {.fn = prv_event, .user_data = (_ctx)}, .task = (_task)

static struct ctx s_ctxs[2] = {
  {CTX_FIELDS(&s_ctxs[0], PebbleTask_App)},
  {CTX_FIELDS(&s_ctxs[1], PebbleTask_Worker)},
};

static struct ctx *prv_ctx(PebbleTask task) {
  for (size_t i = 0; i < sizeof(s_ctxs) / sizeof(s_ctxs[0]); i++) {
    if (s_ctxs[i].task == task) {
      return &s_ctxs[i];
    }
  }
  return nullptr;
}

/* The context of a process that uses the API; s_lock must be held. */
static struct ctx *prv_open_ctx(PebbleTask task) {
  struct ctx *ctx = prv_ctx(task);

  return (ctx != nullptr && ctx->open) ? ctx : nullptr;
}

static struct ctx *prv_get(PebbleTask task) {
  struct ctx *ctx;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ctx = prv_open_ctx(task);
  pbl_mutex_unlock(&s_lock);
  return ctx;
}

static BLECentralResult prv_result(int rc) {
  if (rc > 0) {
    return (BLECentralResult)(BLECentralResultAttErrorBase + (rc & 0xFF));
  }
  switch (rc) {
    case 0:
      return BLECentralResultOk;
    case -EINVAL:
      return BLECentralResultErrorInvalidArgs;
    case -EBUSY:
    case -EALREADY:
      return BLECentralResultErrorBusy;
    case -ENOMEM:
      return BLECentralResultErrorNoResources;
    case -ENOTCONN:
      return BLECentralResultErrorNotConnected;
    case -ETIMEDOUT:
      return BLECentralResultErrorTimeout;
    case -ENOENT:
      return BLECentralResultErrorNotFound;
    case -ECANCELED:
      return BLECentralResultErrorCancelled;
    default:
      return BLECentralResultErrorUnknown;
  }
}

/* s_lock must be held. */
static void prv_copy_in(struct ctx *ctx, const void *src, size_t len) {
  const size_t tail = (ctx->head + ctx->used) % QUEUE_SIZE;
  const size_t first = (len < QUEUE_SIZE - tail) ? len : QUEUE_SIZE - tail;

  memcpy(&ctx->buf[tail], src, first);
  memcpy(ctx->buf, (const uint8_t *)src + first, len - first);
  ctx->used += len;
}

/* s_lock must be held. */
static void prv_copy_out(struct ctx *ctx, void *dst, size_t len) {
  const size_t first = (len < QUEUE_SIZE - ctx->head) ? len : QUEUE_SIZE - ctx->head;

  memcpy(dst, &ctx->buf[ctx->head], first);
  memcpy((uint8_t *)dst + first, ctx->buf, len - first);
  ctx->head = (ctx->head + len) % QUEUE_SIZE;
  ctx->used -= len;
}

/* Room an event was given when it was asked for, 0 for those nobody asked for. */
static size_t prv_reservation(struct ctx *ctx, const struct pbl_bt_central_event *ev) {
  switch (ev->type) {
    case PBL_BT_CENTRAL_EVENT_SCAN_STOPPED:
      if (!ctx->scan_reserved) {
        return 0U;
      }
      ctx->scan_reserved = false;
      return RSV_EVENT;
    case PBL_BT_CENTRAL_EVENT_CONNECTED:
      /* Nothing follows a connection that failed. */
      return (ev->status == 0) ? RSV_EVENT : RSV_CONNECT;
    case PBL_BT_CENTRAL_EVENT_DISCONNECTED:
    case PBL_BT_CENTRAL_EVENT_WRITTEN:
    case PBL_BT_CENTRAL_EVENT_SUBSCRIBED:
      return RSV_EVENT;
    case PBL_BT_CENTRAL_EVENT_DISCOVERED:
      return RSV_DISCOVER;
    case PBL_BT_CENTRAL_EVENT_READ:
      return RSV_READ;
    case PBL_BT_CENTRAL_EVENT_SCAN_REPORT:
    case PBL_BT_CENTRAL_EVENT_MTU:
    case PBL_BT_CENTRAL_EVENT_NOTIFIED:
    default:
      return 0U;
  }
}

static void prv_fill(BLECentralEventRecord *rec, const struct pbl_bt_central_event *ev,
                     BLECharacteristic chrs[BLE_DISCOVER_MAX_CHARACTERISTICS], const void **data,
                     uint16_t *len) {
  *rec = (BLECentralEventRecord){
    .type = (uint8_t)ev->type,
    .result = (uint32_t)prv_result(ev->status),
    .conn = ev->conn,
  };
  *data = nullptr;
  *len = 0U;

  switch (ev->type) {
    case PBL_BT_CENTRAL_EVENT_SCAN_REPORT:
      memcpy(rec->addr.octets, ev->scan.addr.val, sizeof(rec->addr.octets));
      rec->addr.is_random = (ev->scan.addr.type != BLE_ADDR_PUBLIC);
      rec->rssi = ev->scan.rssi;
      rec->flags = (ev->scan.connectable ? BLE_CENTRAL_EVENT_FLAG_CONNECTABLE : 0U) |
                   (ev->scan.scan_rsp ? BLE_CENTRAL_EVENT_FLAG_SCAN_RSP : 0U);
      *data = ev->scan.data;
      *len = ev->scan.len;
      break;
    case PBL_BT_CENTRAL_EVENT_SCAN_STOPPED:
      /* A scan whose time ran out stopped as it should. */
      if (ev->status == -ETIMEDOUT) {
        rec->result = BLECentralResultErrorTimeout;
      }
      break;
    case PBL_BT_CENTRAL_EVENT_MTU:
      rec->result = ev->mtu;
      break;
    case PBL_BT_CENTRAL_EVENT_DISCOVERED:
      for (size_t i = 0; i < ev->disc.num_chrs && i < BLE_DISCOVER_MAX_CHARACTERISTICS; i++) {
        chrs[i] = (BLECharacteristic){
          .value_handle = ev->disc.chrs[i].val_handle,
          .cccd_handle = ev->disc.chrs[i].cccd_handle,
          .properties = ev->disc.chrs[i].properties,
        };
      }
      *data = chrs;
      *len = (uint16_t)(((ev->disc.num_chrs < BLE_DISCOVER_MAX_CHARACTERISTICS)
                             ? ev->disc.num_chrs
                             : BLE_DISCOVER_MAX_CHARACTERISTICS) *
                        sizeof(BLECharacteristic));
      break;
    case PBL_BT_CENTRAL_EVENT_READ:
    case PBL_BT_CENTRAL_EVENT_WRITTEN:
    case PBL_BT_CENTRAL_EVENT_SUBSCRIBED:
    case PBL_BT_CENTRAL_EVENT_NOTIFIED:
      rec->handle = ev->value.handle;
      if (ev->value.indication) {
        rec->flags |= BLE_CENTRAL_EVENT_FLAG_INDICATION;
      }
      *data = ev->value.data;
      *len = ev->value.len;
      break;
    case PBL_BT_CENTRAL_EVENT_DISCONNECTED:
      /* The Bluetooth reason, when the controller gave one. */
      if (ev->reason > BLE_HS_ERR_HCI_BASE && ev->reason <= BLE_HS_ERR_HCI_BASE + 0xFF) {
        rec->result = (uint32_t)(ev->reason - BLE_HS_ERR_HCI_BASE);
      }
      break;
    case PBL_BT_CENTRAL_EVENT_CONNECTED:
    default:
      break;
  }

  if (*data == nullptr) {
    *len = 0U;
  } else if (*len > BLE_CENTRAL_MAX_VALUE_LEN) {
    *len = BLE_CENTRAL_MAX_VALUE_LEN;
  }
  rec->data_len = *len;
  rec->size = (uint16_t)(HDR + *len);
}

/* Called on the host task, and by the central on the caller's thread for some answers. */
static void prv_event(struct pbl_bt_central_client *client, const struct pbl_bt_central_event *ev) {
  struct ctx *ctx = client->user_data;
  BLECharacteristic chrs[BLE_DISCOVER_MAX_CHARACTERISTICS];
  BLECentralEventRecord rec;
  const void *data;
  uint16_t len;
  bool signal = false;

  prv_fill(&rec, ev, chrs, &data, &len);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (!ctx->open || ctx->buf == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return;
  }

  const size_t rsv = prv_reservation(ctx, ev);

  if (rsv != 0U) {
    /* Room was kept for it: it fits. */
    ctx->reserved = (ctx->reserved > rsv) ? ctx->reserved - rsv : 0U;
  } else if (ctx->used + ctx->reserved + rec.size > QUEUE_SIZE) {
    ctx->dropped++;
    pbl_mutex_unlock(&s_lock);
    return;
  }

  if (ctx->used + rec.size > QUEUE_SIZE) {
    /* Never, as the room is kept; yet nothing is overwritten. */
    ctx->dropped++;
  } else {
    prv_copy_in(ctx, &rec, HDR);
    if (len != 0U) {
      prv_copy_in(ctx, data, len);
    }
  }

  const uint64_t now = pbl_uptime_ms();

  if (!ctx->signaled || now - ctx->signaled_at >= RESIGNAL_MS) {
    ctx->signaled = true;
    ctx->signaled_at = now;
    signal = true;
  }
  pbl_mutex_unlock(&s_lock);

  if (signal) {
    pbl_wire_publish(&ble_central_chan, (void *)(uintptr_t)ctx->task);
  }
}

/* Keeps room for an answer; s_lock must not be held, as the central may answer at once. */
static struct ctx *prv_reserve(PebbleTask task, size_t rsv, BLECentralResult *result) {
  struct ctx *ctx;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ctx = prv_open_ctx(task);
  if (ctx == nullptr) {
    *result = BLECentralResultErrorInvalidArgs;
  } else if (ctx->used + ctx->reserved + rsv > QUEUE_SIZE) {
    *result = BLECentralResultErrorBusy;
    ctx = nullptr;
  } else {
    ctx->reserved += rsv;
    *result = BLECentralResultOk;
  }
  pbl_mutex_unlock(&s_lock);

  return ctx;
}

static BLECentralResult prv_settle(struct ctx *ctx, size_t rsv, int rc) {
  if (rc != 0) {
    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    ctx->reserved = (ctx->reserved > rsv) ? ctx->reserved - rsv : 0U;
    pbl_mutex_unlock(&s_lock);
  }
  return prv_result(rc);
}

/* Uuid is big-endian; NimBLE wants little-endian, and the short forms of SIG UUIDs. */
static void prv_uuid(ble_uuid_any_t *out, const Uuid *uuid) {
  static const uint8_t base[16] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
                                   0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};
  const uint8_t *be = (const uint8_t *)uuid;

  if (memcmp(&be[4], &base[4], sizeof(base) - 4U) == 0) {
    if (be[0] == 0U && be[1] == 0U) {
      out->u16 = (ble_uuid16_t){
        .u.type = BLE_UUID_TYPE_16,
        .value = (uint16_t)((be[2] << 8) | be[3]),
      };
    } else {
      out->u32 = (ble_uuid32_t){
        .u.type = BLE_UUID_TYPE_32,
        .value = ((uint32_t)be[0] << 24) | ((uint32_t)be[1] << 16) | ((uint32_t)be[2] << 8) | be[3],
      };
    }
    return;
  }

  out->u128.u.type = BLE_UUID_TYPE_128;
  for (size_t i = 0; i < 16U; i++) {
    out->u128.value[i] = be[15U - i];
  }
}

bool ble_central_service_is_supported(void) {
  return pbl_bt_central_is_supported();
}

static bool prv_identify(PebbleTask task, Uuid *uuid, bool *needs_grant) {
  const PebbleProcessMd *md = (task == PebbleTask_App) ? app_manager_get_current_app_md()
                                                       : worker_manager_get_current_worker_md();

  if (md == nullptr) {
    return false;
  }
  *uuid = md->uuid;
  *needs_grant = (md->process_storage != ProcessStorageBuiltin);
  return true;
}

/* Asked as something starts; a grant withdrawn meanwhile is caught by prv_recheck(). */
static bool prv_granted(struct ctx *ctx, uint32_t *revocations) {
  Uuid uuid;
  bool needs_grant;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  uuid = ctx->uuid;
  needs_grant = ctx->needs_grant;
  *revocations = ctx->revocations;
  pbl_mutex_unlock(&s_lock);

  return !needs_grant || app_db_bluetooth_granted(&uuid);
}

static void prv_recheck(struct ctx *ctx, uint32_t revocations) {
  bool revoked;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  revoked = (ctx->revocations != revocations);
  pbl_mutex_unlock(&s_lock);

  if (revoked) {
    pbl_bt_central_client_stop(&ctx->client);
  }
}

BLECentralResult ble_central_service_open(PebbleTask task) {
  struct ctx *ctx = prv_ctx(task);
  bool needs_grant;
  uint8_t *buf;
  Uuid uuid;

  if (ctx == nullptr || !prv_identify(task, &uuid, &needs_grant)) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (!pbl_bt_central_is_supported()) {
    return BLECentralResultErrorNotSupported;
  }
  if (needs_grant && !app_db_bluetooth_granted(&uuid)) {
    return BLECentralResultErrorPermissionDenied;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (ctx->open) {
    pbl_mutex_unlock(&s_lock);
    return BLECentralResultOk;
  }
  pbl_mutex_unlock(&s_lock);

  buf = pbl_malloc(QUEUE_SIZE);
  if (buf == nullptr) {
    return BLECentralResultErrorNoResources;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (ctx->open) {
    pbl_mutex_unlock(&s_lock);
    pbl_free(buf);
    return BLECentralResultOk;
  }
  *ctx = (struct ctx){CTX_FIELDS(ctx, task)};
  ctx->open = true;
  ctx->buf = buf;
  ctx->uuid = uuid;
  ctx->needs_grant = needs_grant;
  pbl_mutex_unlock(&s_lock);

  if (pbl_bt_central_client_add(&ctx->client) != 0) {
    ble_central_service_close(task);
    return BLECentralResultErrorUnknown;
  }
  return BLECentralResultOk;
}

void ble_central_service_close(PebbleTask task) {
  struct ctx *ctx = prv_ctx(task);
  uint8_t *buf;

  if (ctx == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (!ctx->open) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  /* What the central still tells is dropped from here on. */
  ctx->open = false;
  buf = ctx->buf;
  ctx->buf = nullptr;
  pbl_mutex_unlock(&s_lock);

  pbl_bt_central_client_release(&ctx->client);
  pbl_free(buf);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (!ctx->open) {
    *ctx = (struct ctx){CTX_FIELDS(ctx, task)};
  }
  pbl_mutex_unlock(&s_lock);
}

BLECentralResult ble_central_service_scan_start(PebbleTask task, const BLECentralScanRequest *req) {
  struct pbl_bt_central_scan_params params = {
    .active = req->active,
    .filter_duplicates = req->filter_duplicates,
    .duration_ms = req->duration_ms,
  };
  BLECentralResult result;
  uint32_t revocations;
  struct ctx *ctx;
  size_t rsv;
  int rc;

  if (req->num_uuids > BLE_SCAN_MAX_SERVICE_UUIDS ||
      memchr(req->name_prefix, '\0', sizeof(req->name_prefix)) == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  params.num_uuids = req->num_uuids;
  for (size_t i = 0; i < req->num_uuids; i++) {
    prv_uuid(&params.uuids[i], &req->uuids[i]);
  }
  static_assert(sizeof(params.name_prefix) == sizeof(req->name_prefix));
  memcpy(params.name_prefix, req->name_prefix, sizeof(params.name_prefix));

  ctx = prv_get(task);
  if (ctx == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (!prv_granted(ctx, &revocations)) {
    return BLECentralResultErrorPermissionDenied;
  }

  /* A scan that replaces one stops once: its room is kept already. */
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ctx = prv_open_ctx(task);
  if (ctx == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return BLECentralResultErrorInvalidArgs;
  }
  rsv = ctx->scan_reserved ? 0U : RSV_EVENT;
  if (ctx->used + ctx->reserved + rsv > QUEUE_SIZE) {
    pbl_mutex_unlock(&s_lock);
    return BLECentralResultErrorBusy;
  }
  ctx->reserved += rsv;
  ctx->scan_reserved = true;
  pbl_mutex_unlock(&s_lock);

  rc = pbl_bt_central_scan_start(&ctx->client, &params);
  if (rc != 0 && rsv != 0U) {
    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    ctx->scan_reserved = false;
    pbl_mutex_unlock(&s_lock);
  }
  if (rc == 0) {
    prv_recheck(ctx, revocations);
  }
  result = prv_settle(ctx, rsv, rc);
  return (rc == -ENOTCONN) ? BLECentralResultErrorBluetoothOff : result;
}

BLECentralResult ble_central_service_scan_stop(PebbleTask task) {
  struct ctx *ctx;
  int rc;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ctx = prv_open_ctx(task);
  pbl_mutex_unlock(&s_lock);
  if (ctx == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }

  /* Its answer has its room already. */
  rc = pbl_bt_central_scan_stop(&ctx->client);
  return (rc == -EALREADY) ? BLECentralResultErrorInvalidArgs : prv_result(rc);
}

BLECentralResult ble_central_service_connect(PebbleTask task, const BLEAddress *addr,
                                             uint32_t timeout_ms, BLECentralPriority priority,
                                             BLEConnection *conn) {
  ble_addr_t ble_addr = {.type = addr->is_random ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC};
  BLECentralResult result;
  uint32_t revocations;
  struct ctx *ctx;
  uint32_t id = 0U;
  int rc;

  *conn = 0U;
  if (priority > BLECentralPriorityLowPower) {
    return BLECentralResultErrorInvalidArgs;
  }
  memcpy(ble_addr.val, addr->octets, sizeof(ble_addr.val));

  ctx = prv_get(task);
  if (ctx == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (!prv_granted(ctx, &revocations)) {
    return BLECentralResultErrorPermissionDenied;
  }

  ctx = prv_reserve(task, RSV_CONNECT, &result);
  if (ctx == nullptr) {
    return result;
  }

  rc = pbl_bt_central_connect(&ctx->client, &ble_addr, timeout_ms,
                              (enum pbl_bt_central_conn_priority)priority, &id);
  if (rc == 0) {
    *conn = id;
    prv_recheck(ctx, revocations);
  }
  result = prv_settle(ctx, RSV_CONNECT, rc);
  return (rc == -ENOTCONN) ? BLECentralResultErrorBluetoothOff : result;
}

BLECentralResult ble_central_service_disconnect(PebbleTask task, BLEConnection conn) {
  struct ctx *ctx = prv_get(task);

  if (ctx == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  return prv_result(pbl_bt_central_disconnect(&ctx->client, conn));
}

BLECentralResult ble_central_service_set_priority(PebbleTask task, BLEConnection conn,
                                                  BLECentralPriority priority) {
  struct ctx *ctx = prv_get(task);

  if (ctx == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (priority > BLECentralPriorityLowPower) {
    return BLECentralResultErrorInvalidArgs;
  }
  return prv_result(
      pbl_bt_central_set_priority(&ctx->client, conn, (enum pbl_bt_central_conn_priority)priority));
}

BLECentralResult ble_central_service_discover(PebbleTask task, BLEConnection conn,
                                              const Uuid *service, const Uuid *chrs,
                                              uint8_t num_chrs) {
  ble_uuid_any_t svc_uuid;
  ble_uuid_any_t chr_uuids[BLE_DISCOVER_MAX_CHARACTERISTICS];
  BLECentralResult result;
  struct ctx *ctx;

  if (num_chrs == 0U || num_chrs > BLE_DISCOVER_MAX_CHARACTERISTICS) {
    return BLECentralResultErrorInvalidArgs;
  }
  prv_uuid(&svc_uuid, service);
  for (size_t i = 0; i < num_chrs; i++) {
    prv_uuid(&chr_uuids[i], &chrs[i]);
  }

  ctx = prv_reserve(task, RSV_DISCOVER, &result);
  if (ctx == nullptr) {
    return result;
  }
  return prv_settle(ctx, RSV_DISCOVER,
                    pbl_bt_central_discover(&ctx->client, conn, &svc_uuid, chr_uuids, num_chrs));
}

BLECentralResult ble_central_service_read(PebbleTask task, BLEConnection conn, uint16_t handle) {
  BLECentralResult result;
  struct ctx *ctx = prv_reserve(task, RSV_READ, &result);

  if (ctx == nullptr) {
    return result;
  }
  return prv_settle(ctx, RSV_READ, pbl_bt_central_read(&ctx->client, conn, handle));
}

BLECentralResult ble_central_service_write(PebbleTask task, BLEConnection conn, uint16_t handle,
                                           const void *data, uint16_t len, bool with_rsp) {
  BLECentralResult result;
  struct ctx *ctx = prv_reserve(task, RSV_EVENT, &result);

  if (ctx == nullptr) {
    return result;
  }
  return prv_settle(ctx, RSV_EVENT,
                    pbl_bt_central_write(&ctx->client, conn, handle, data, len, with_rsp));
}

BLECentralResult ble_central_service_subscribe(PebbleTask task, BLEConnection conn,
                                               uint16_t cccd_handle, uint16_t value) {
  BLECentralResult result;
  struct ctx *ctx = prv_reserve(task, RSV_EVENT, &result);

  if (ctx == nullptr) {
    return result;
  }
  return prv_settle(ctx, RSV_EVENT,
                    pbl_bt_central_subscribe(&ctx->client, conn, cccd_handle, value));
}

uint16_t ble_central_service_get_mtu(PebbleTask task, BLEConnection conn) {
  struct ctx *ctx = prv_get(task);

  return (ctx == nullptr) ? 0U : pbl_bt_central_get_mtu(&ctx->client, conn);
}

size_t ble_central_service_pop_event(PebbleTask task, void *buf, size_t size, uint32_t *dropped) {
  BLECentralEventRecord rec;
  struct ctx *ctx;
  size_t len = 0U;

  *dropped = 0U;
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ctx = prv_open_ctx(task);
  if (ctx == nullptr || size < BLE_CENTRAL_MAX_RECORD_SIZE) {
    pbl_mutex_unlock(&s_lock);
    return 0U;
  }
  *dropped = ctx->dropped;
  ctx->dropped = 0U;
  if (ctx->used == 0U) {
    /* Told again once there is something. */
    ctx->signaled = false;
    pbl_mutex_unlock(&s_lock);
    return 0U;
  }

  prv_copy_out(ctx, &rec, HDR);
  len = rec.size;
  memcpy(buf, &rec, HDR);
  if (len > HDR) {
    prv_copy_out(ctx, (uint8_t *)buf + HDR, len - HDR);
  }
  pbl_mutex_unlock(&s_lock);

  return len;
}

void ble_central_service_handle_permission_changed(const Uuid *uuid, bool granted) {
  struct ctx *revoked[sizeof(s_ctxs) / sizeof(s_ctxs[0])];
  size_t num = 0U;

  if (granted) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0; i < sizeof(s_ctxs) / sizeof(s_ctxs[0]); i++) {
    struct ctx *ctx = &s_ctxs[i];

    if (ctx->open && ctx->needs_grant && (uuid == nullptr || uuid_equal(uuid, &ctx->uuid))) {
      ctx->revocations++;
      revoked[num++] = ctx;
    }
  }
  pbl_mutex_unlock(&s_lock);

  /* The process is told as usual, then refused what it starts. */
  for (size_t i = 0; i < num; i++) {
    PBL_LOG_DBG("Bluetooth withdrawn from task %d", (int)revoked[i]->task);
    pbl_bt_central_client_stop(&revoked[i]->client);
  }
}

void ble_central_service_process_cleanup(PebbleTask task) {
  ble_central_service_close(task);
}
