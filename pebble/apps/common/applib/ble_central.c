/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <string.h>

#include <pbl/kernel/fatal.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/ble_central.h>
#include <pebble/applib/ble_central_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/ble_central.h>
#include <pebble/syscalls.h>

static BLECentralState *prv_get_state(void) {
  const PebbleTask task = pebble_task_get_current();

  if (task == PebbleTask_App) {
    return app_state_get_ble_central_state();
  }
  if (task == PebbleTask_Worker) {
    return worker_state_get_ble_central_state();
  }
  return nullptr;
}

static void prv_dispatch(const BLECentralSession *session, const BLECentralEventRecord *rec,
                         const uint8_t *data) {
  const BLECentralHandlers *h = &session->handlers;
  const BLECentralResult result = (BLECentralResult)rec->result;
  void *ctx = session->context;

  switch ((BLECentralEventType)rec->type) {
    case BLECentralEventScanReport:
      if (h->scan_report != nullptr) {
        const BLEScanReport report = {
          .address = rec->addr,
          .rssi = rec->rssi,
          .connectable = (rec->flags & BLE_CENTRAL_EVENT_FLAG_CONNECTABLE) != 0U,
          .scan_response = (rec->flags & BLE_CENTRAL_EVENT_FLAG_SCAN_RSP) != 0U,
          .data = data,
          .data_length = (uint8_t)rec->data_len,
        };
        h->scan_report(&report, ctx);
      }
      break;
    case BLECentralEventScanStopped:
      if (h->scan_stopped != nullptr) {
        h->scan_stopped(result, ctx);
      }
      break;
    case BLECentralEventConnected:
      if (h->connected != nullptr) {
        h->connected(rec->conn, result, ctx);
      }
      break;
    case BLECentralEventDisconnected:
      if (h->disconnected != nullptr) {
        h->disconnected(rec->conn, (uint8_t)rec->result, ctx);
      }
      break;
    case BLECentralEventMtu:
      if (h->mtu_changed != nullptr) {
        h->mtu_changed(rec->conn, (uint16_t)rec->result, ctx);
      }
      break;
    case BLECentralEventDiscovered:
      if (h->discovered != nullptr) {
        h->discovered(rec->conn, result, (const BLECharacteristic *)data,
                      (uint8_t)(rec->data_len / sizeof(BLECharacteristic)), ctx);
      }
      break;
    case BLECentralEventRead:
      if (h->read != nullptr) {
        h->read(rec->conn, rec->handle, result, data, rec->data_len, ctx);
      }
      break;
    case BLECentralEventWritten:
      if (h->written != nullptr) {
        h->written(rec->conn, rec->handle, result, ctx);
      }
      break;
    case BLECentralEventSubscribed:
      if (h->subscribed != nullptr) {
        h->subscribed(rec->conn, rec->handle, result, ctx);
      }
      break;
    case BLECentralEventNotified:
      if (h->notified != nullptr) {
        h->notified(rec->conn, rec->handle, data, rec->data_len, ctx);
      }
      break;
    default:
      break;
  }
}

static void prv_handle_events(void *data, void *context) {
  BLECentralState *state = prv_get_state();
  BLECentralSession *session = context;
  const PebbleTask task = (PebbleTask)(uintptr_t)data;

  if (task != pebble_task_get_current() || state == nullptr || state->session != session) {
    return;
  }

  /* A handler may release, freeing the session, or release and start again: then this drain is
   * over, and the session is not touched again. */
  const uint32_t generation = state->generation;

  while (state->generation == generation) {
    uint32_t dropped = 0U;
    const uint32_t len =
        sys_ble_central_pop_event(session->buf, BLE_CENTRAL_MAX_RECORD_SIZE, &dropped);

    if (dropped != 0U) {
      session->dropped += dropped;
      PBL_LOG_WRN("BLE central: %" PRIu32 " events dropped", dropped);
    }
    if (len < sizeof(BLECentralEventRecord)) {
      break;
    }

    BLECentralEventRecord rec;

    memcpy(&rec, session->buf, sizeof(rec));
    if (rec.data_len > len - sizeof(rec)) {
      break;
    }
    prv_dispatch(session, &rec, session->buf + sizeof(rec));
  }
}

void ble_central_state_init(BLECentralState *state) {
  *state = (BLECentralState){};
}

bool ble_central_is_supported(void) {
  return sys_ble_central_is_supported();
}

BLECentralResult ble_central_set_handlers(BLECentralHandlers handlers, void *context) {
  BLECentralState *state = prv_get_state();

  if (state == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }

  BLECentralSession *session = state->session;

  if (session == nullptr) {
    session = applib_malloc(sizeof(*session) + BLE_CENTRAL_MAX_RECORD_SIZE);
    if (session == nullptr) {
      return BLECentralResultErrorNoResources;
    }

    const BLECentralResult result = (BLECentralResult)sys_ble_central_open();

    if (result != BLECentralResultOk) {
      applib_free(session);
      return result;
    }
    *session = (BLECentralSession){
      .subscriber = {
        .chan = &ble_central_chan,
        .fn = prv_handle_events,
        .context = session,
      },
    };
    state->session = session;
    pbl_wire_subscribe(&session->subscriber);
  }
  session->handlers = handlers;
  session->context = context;
  return BLECentralResultOk;
}

void ble_central_release(void) {
  BLECentralState *state = prv_get_state();

  if (state == nullptr || state->session == nullptr) {
    return;
  }

  BLECentralSession *session = state->session;

  sys_ble_central_close();
  pbl_wire_unsubscribe(&session->subscriber);
  state->session = nullptr;
  state->generation++;
  applib_free(session);
}

static BLECentralState *prv_open_state(void) {
  BLECentralState *state = prv_get_state();

  return (state != nullptr && state->session != nullptr) ? state : nullptr;
}

BLECentralResult ble_central_scan_start(const BLEScanFilter *filter) {
  BLECentralScanRequest req = {};
  size_t prefix_len = 0U;

  if (prv_open_state() == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (filter == nullptr || filter->num_service_uuids > BLE_SCAN_MAX_SERVICE_UUIDS ||
      (filter->num_service_uuids != 0U && filter->service_uuids == nullptr)) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (filter->name_prefix != nullptr) {
    prefix_len = strnlen(filter->name_prefix, BLE_SCAN_MAX_NAME_PREFIX + 1U);
    if (prefix_len > BLE_SCAN_MAX_NAME_PREFIX) {
      return BLECentralResultErrorInvalidArgs;
    }
    memcpy(req.name_prefix, filter->name_prefix, prefix_len);
  }
  if (filter->num_service_uuids != 0U) {
    memcpy(req.uuids, filter->service_uuids, filter->num_service_uuids * sizeof(Uuid));
  }
  req.num_uuids = filter->num_service_uuids;
  req.active = filter->active;
  req.filter_duplicates = filter->filter_duplicates;
  req.duration_ms = filter->duration_ms;

  return (BLECentralResult)sys_ble_central_scan_start(&req);
}

BLECentralResult ble_central_scan_stop(void) {
  if (prv_open_state() == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  return (BLECentralResult)sys_ble_central_scan_stop();
}

BLECentralResult ble_central_connect(const BLEAddress *address, uint32_t timeout_ms,
                                     BLECentralPriority priority, BLEConnection *conn) {
  BLEConnection id = 0U;

  if (conn != nullptr) {
    *conn = 0U;
  }
  if (prv_open_state() == nullptr || address == nullptr || conn == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }

  const BLECentralResult result =
      (BLECentralResult)sys_ble_central_connect(address, timeout_ms, (uint32_t)priority, &id);

  *conn = id;
  return result;
}

BLECentralResult ble_central_disconnect(BLEConnection conn) {
  if (prv_open_state() == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  return (BLECentralResult)sys_ble_central_disconnect(conn);
}

BLECentralResult ble_central_set_priority(BLEConnection conn, BLECentralPriority priority) {
  if (prv_open_state() == nullptr) {
    return BLECentralResultErrorInvalidArgs;
  }
  return (BLECentralResult)sys_ble_central_set_priority(conn, (uint32_t)priority);
}

BLECentralResult ble_central_discover(BLEConnection conn, const Uuid *service,
                                      const Uuid *characteristics, uint8_t num_characteristics) {
  if (prv_open_state() == nullptr || service == nullptr || characteristics == nullptr ||
      num_characteristics == 0U || num_characteristics > BLE_DISCOVER_MAX_CHARACTERISTICS) {
    return BLECentralResultErrorInvalidArgs;
  }
  return (BLECentralResult)sys_ble_central_discover(conn, service, characteristics,
                                                    num_characteristics);
}

BLECentralResult ble_central_read(BLEConnection conn, uint16_t value_handle) {
  if (prv_open_state() == nullptr || value_handle == 0U) {
    return BLECentralResultErrorInvalidArgs;
  }
  return (BLECentralResult)sys_ble_central_read(conn, value_handle);
}

static BLECentralResult prv_write(BLEConnection conn, uint16_t value_handle, const void *data,
                                  uint16_t length, bool with_rsp) {
  if (prv_open_state() == nullptr || value_handle == 0U || data == nullptr || length == 0U ||
      length > BLE_WRITE_MAX_LENGTH) {
    return BLECentralResultErrorInvalidArgs;
  }
  return (BLECentralResult)sys_ble_central_write(conn, value_handle, data, length, with_rsp);
}

BLECentralResult ble_central_write(BLEConnection conn, uint16_t value_handle, const void *data,
                                   uint16_t length) {
  return prv_write(conn, value_handle, data, length, true);
}

BLECentralResult ble_central_write_without_response(BLEConnection conn, uint16_t value_handle,
                                                    const void *data, uint16_t length) {
  return prv_write(conn, value_handle, data, length, false);
}

BLECentralResult ble_central_subscribe(BLEConnection conn, const BLECharacteristic *characteristic,
                                       bool enable) {
  uint16_t value = 0U;

  if (prv_open_state() == nullptr || characteristic == nullptr ||
      characteristic->cccd_handle == 0U) {
    return BLECentralResultErrorInvalidArgs;
  }
  if (enable) {
    if ((characteristic->properties & BLE_CHARACTERISTIC_PROPERTY_NOTIFY) != 0U) {
      value = 0x0001U;
    } else if ((characteristic->properties & BLE_CHARACTERISTIC_PROPERTY_INDICATE) != 0U) {
      value = 0x0002U;
    } else {
      return BLECentralResultErrorInvalidArgs;
    }
  }
  return (BLECentralResult)sys_ble_central_subscribe(conn, characteristic->cccd_handle, value);
}

uint16_t ble_central_get_mtu(BLEConnection conn) {
  if (prv_open_state() == nullptr) {
    return 0U;
  }
  return (uint16_t)sys_ble_central_get_mtu(conn);
}

const uint8_t *ble_ad_find(const uint8_t *data, size_t length, uint8_t type, uint8_t *out_length) {
  size_t i = 0U;

  if (out_length != nullptr) {
    *out_length = 0U;
  }
  if (data == nullptr) {
    return nullptr;
  }
  /* Each structure is its length, which counts the type, then the type and what it holds. */
  while (i < length) {
    const uint8_t len = data[i];

    if (len == 0U || len > length - i - 1U) {
      return nullptr;
    }
    if (data[i + 1U] == type) {
      if (out_length != nullptr) {
        *out_length = (uint8_t)(len - 1U);
      }
      return &data[i + 2U];
    }
    i += 1U + len;
  }
  return nullptr;
}
