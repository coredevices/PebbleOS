/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/clients/gap.h>
#include <pbl/bluetooth/gap.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>

#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_uuid.h>
#include <pebble/services/bluetooth/advertising.h>
#include <pebble/services/bluetooth/bonding.h>
#include <pebble/services/bluetooth/gateway.h>
#include <pebble/services/bluetooth/link.h>
#include <pebble/system/reboot_reason.h>
#include <services/gatt/ble_svc_gatt.h>

PBL_LOG_MODULE_DECLARE(service_bluetooth, CONFIG_SERVICE_BLUETOOTH_LOG_LEVEL);

static PBL_MUTEX_DEFINE(s_lock);
static struct ble_gap_event_listener s_listener;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_is_gateway;
static char s_peer_name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
static bool s_changed_subscribed;
static bool s_changed_sent;

static void prv_service_changed(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_changed_work, prv_service_changed);

PBL_WIRE_CHANNEL_DEFINE(bt_connection_chan);
PBL_WIRE_CHANNEL_DEFINE(bt_peer_name_chan);

static void prv_notify_connection(bool connected) {
  pbl_wire_publish(&bt_connection_chan, (void *)(uintptr_t)connected);
}

static void prv_stop_interval_timers(void) {
  PBL_ANALYTICS_TIMER_STOP(ble_conn_itvl_min_time_ms);
  PBL_ANALYTICS_TIMER_STOP(ble_conn_itvl_mid_time_ms);
  PBL_ANALYTICS_TIMER_STOP(ble_conn_itvl_other_time_ms);
  PBL_ANALYTICS_TIMER_STOP(ble_conn_slave_lat0_time_ms);
}

/* How long the link spends at the intervals of the fast and of the slow response times. */
static void prv_start_interval_timers(const struct ble_gap_conn_desc *desc) {
  prv_stop_interval_timers();

  if (desc->conn_itvl == BLE_GAP_CONN_ITVL_MS(CONFIG_BT_RESPONSE_TIME_MIN_INTERVAL_MS)) {
    PBL_ANALYTICS_TIMER_START(ble_conn_itvl_min_time_ms);
  } else if (desc->conn_itvl >= BLE_GAP_CONN_ITVL_MS(CONFIG_BT_RESPONSE_TIME_MAX_INTERVAL_MIN_MS) &&
             desc->conn_itvl <= BLE_GAP_CONN_ITVL_MS(CONFIG_BT_RESPONSE_TIME_MAX_INTERVAL_MAX_MS)) {
    PBL_ANALYTICS_TIMER_START(ble_conn_itvl_mid_time_ms);
  } else {
    PBL_ANALYTICS_TIMER_START(ble_conn_itvl_other_time_ms);
  }

  /* The intervals do not tell a link that never got its latency: several times the duty. */
  if (desc->conn_latency == 0) {
    PBL_ANALYTICS_TIMER_START(ble_conn_slave_lat0_time_ms);
  }
}

static void prv_count_disconnect(uint8_t reason) {
  switch (reason) {
    case BLE_ERR_CONN_SPVN_TMO:
      PBL_ANALYTICS_ADD(ble_disconnect_conn_spvn_tmo_count, 1);
      break;
    case BLE_ERR_REM_USER_CONN_TERM:
      PBL_ANALYTICS_ADD(ble_disconnect_rem_user_term_count, 1);
      break;
    case BLE_ERR_CONN_TERM_LOCAL:
      PBL_ANALYTICS_ADD(ble_disconnect_conn_term_local_count, 1);
      break;
    case BLE_ERR_LMP_LL_RSP_TMO:
      PBL_ANALYTICS_ADD(ble_disconnect_lmp_ll_rsp_tmo_count, 1);
      break;
    case BLE_ERR_CONN_ESTABLISHMENT:
      PBL_ANALYTICS_ADD(ble_disconnect_conn_establishment_count, 1);
      break;
    default:
      PBL_ANALYTICS_ADD(ble_disconnect_other_count, 1);
      break;
  }
}

static bool prv_is_bonded(const struct ble_gap_conn_desc *desc) {
  return pbl_bt_bond_get(&desc->peer_id_addr, nullptr) == 0;
}

/* s_lock must be held. */
static void prv_update_gateway(void) {
  struct ble_gap_conn_desc desc;

  if (s_is_gateway || ble_gap_conn_find(s_conn_handle, &desc) != 0 || !desc.sec_state.encrypted ||
      !prv_is_bonded(&desc)) {
    return;
  }

  s_is_gateway = true;
  bt_gateway_connected(s_conn_handle);
}

static void prv_service_changed(struct pbl_work *work) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  const bool send =
      s_changed_subscribed && !s_changed_sent && !pbl_delayed_work_is_pending(&s_changed_work);
  if (send) {
    s_changed_sent = true;
  }
  pbl_mutex_unlock(&s_lock);

  if (send) {
    ble_svc_gatt_changed(0x0001, 0xffff);
  }
}

static void prv_handle_subscribe(const struct ble_gap_event *event) {
  static const ble_uuid16_t svc = BLE_UUID16_INIT(BLE_GATT_SVC_UUID16);
  static const ble_uuid16_t chr = BLE_UUID16_INIT(BLE_SVC_GATT_CHR_SERVICE_CHANGED_UUID16);
  uint16_t handle;

#ifndef CONFIG_FIRMWARE_METADATA_RECOVERY
  static unsigned int remaining = 5;
  if (reboot_reason_get_last_reboot_reason() != RebootReasonCode_SoftwareUpdate ||
      (event->subscribe.cur_indicate && !remaining)) {
    return;
  }
#endif

  if (event->subscribe.cur_indicate == event->subscribe.prev_indicate ||
      ble_gatts_find_chr(&svc.u, &chr.u, nullptr, &handle) != 0 ||
      event->subscribe.attr_handle != handle) {
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (event->subscribe.conn_handle == s_conn_handle && !s_changed_sent) {
    s_changed_subscribed = event->subscribe.cur_indicate;
    if (s_changed_subscribed) {
      // Let iOS finish discovering GAP before invalidating its cached handles.
      pbl_delayed_work_reschedule(&pbl_sys_workq, &s_changed_work, PBL_SEC(10));
#ifndef CONFIG_FIRMWARE_METADATA_RECOVERY
      remaining--;
#endif
    } else {
      pbl_delayed_work_cancel(&s_changed_work);
    }
  }
  pbl_mutex_unlock(&s_lock);
}

static void prv_handle_connect(const struct ble_gap_event *event) {
  struct ble_gap_conn_desc desc;

  if (event->connect.status != 0 || ble_gap_conn_find(event->connect.conn_handle, &desc) != 0) {
    return;
  }

  PBL_LOG_INFO("Connected: handle %u, interval %u, latency %u, timeout %u", desc.conn_handle,
               desc.conn_itvl, desc.conn_latency, desc.supervision_timeout);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_conn_handle = desc.conn_handle;
  s_changed_sent = false;
  s_changed_subscribed = false;
  s_is_gateway = false;
  s_peer_name[0] = '\0';
  pbl_mutex_unlock(&s_lock);

  prv_start_interval_timers(&desc);
  prv_notify_connection(true);
}

static void prv_handle_disconnect(const struct ble_gap_event *event) {
  /* What is left of the host's reason is HCI's. */
  const uint8_t reason = (uint8_t)event->disconnect.reason;
  bool was_gateway;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (event->disconnect.conn.conn_handle != s_conn_handle) {
    pbl_mutex_unlock(&s_lock);
    return;
  }
  s_changed_subscribed = false;
  pbl_delayed_work_cancel(&s_changed_work);
  was_gateway = s_is_gateway;
  s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
  s_is_gateway = false;
  s_peer_name[0] = '\0';
  pbl_mutex_unlock(&s_lock);

  PBL_LOG_INFO("Disconnected: handle %u, reason 0x%02x", event->disconnect.conn.conn_handle,
               reason);

  prv_stop_interval_timers();
  prv_count_disconnect(reason);
  prv_notify_connection(false);
  if (was_gateway) {
    bt_gateway_disconnected();
  }
}

static void prv_handle_enc_change(const struct ble_gap_event *event) {
  if (event->enc_change.status != 0) {
    PBL_LOG_ERR("Encryption failed (0x%04x)", (uint16_t)event->enc_change.status);
    return;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (event->enc_change.conn_handle == s_conn_handle) {
    prv_update_gateway();
  }
  pbl_mutex_unlock(&s_lock);
}

static void prv_handle_conn_update(const struct ble_gap_event *event) {
  struct ble_gap_conn_desc desc;

  if (event->conn_update.status != 0) {
    PBL_LOG_ERR("Connection parameters update failed (0x%04x)",
                (uint16_t)event->conn_update.status);
    return;
  }

  if (ble_gap_conn_find(event->conn_update.conn_handle, &desc) != 0) {
    return;
  }

  PBL_LOG_INFO("Connection parameters: interval %u, latency %u, timeout %u", desc.conn_itvl,
               desc.conn_latency, desc.supervision_timeout);
  prv_start_interval_timers(&desc);
  PBL_ANALYTICS_ADD(ble_conn_param_update_count, 1);
}

static int prv_gap_event(struct ble_gap_event *event, void *arg) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
      prv_handle_connect(event);
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      prv_handle_disconnect(event);
      break;
    case BLE_GAP_EVENT_ENC_CHANGE:
      prv_handle_enc_change(event);
      break;
    case BLE_GAP_EVENT_SUBSCRIBE:
      prv_handle_subscribe(event);
      break;
    case BLE_GAP_EVENT_CONN_UPDATE:
      prv_handle_conn_update(event);
      break;
    default:
      break;
  }

  return 0;
}

void bt_link_init(void) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
  s_is_gateway = false;
  s_peer_name[0] = '\0';
  pbl_mutex_unlock(&s_lock);

  /* Listeners outlive the stack: a second registration is refused. */
  (void)ble_gap_event_listener_register(&s_listener, prv_gap_event, nullptr);
}

void bt_link_deinit(void) {
  uint16_t conn_handle;
  bool was_gateway;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn_handle = s_conn_handle;
  s_changed_subscribed = false;
  pbl_delayed_work_cancel(&s_changed_work);
  was_gateway = s_is_gateway;
  s_is_gateway = false;
  pbl_mutex_unlock(&s_lock);

  /* The disconnection may not be reported once the stack stops. */
  prv_notify_connection(false);
  if (was_gateway) {
    bt_gateway_disconnected();
  }

  if (conn_handle != BLE_HS_CONN_HANDLE_NONE) {
    (void)ble_gap_terminate(conn_handle, BLE_ERR_REM_USER_CONN_TERM);
  }
}

uint16_t bt_link_get_conn_handle(void) {
  uint16_t conn_handle;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  conn_handle = s_conn_handle;
  pbl_mutex_unlock(&s_lock);

  return conn_handle;
}

bool bt_link_is_connected(void) {
  return bt_link_get_conn_handle() != BLE_HS_CONN_HANDLE_NONE;
}

bool bt_link_is_connected_to(const ble_addr_t *identity) {
  struct ble_gap_conn_desc desc;

  return ble_gap_conn_find(bt_link_get_conn_handle(), &desc) == 0 &&
         ble_addr_cmp(&desc.peer_id_addr, identity) == 0;
}

static void prv_peer_name_changed_cb(void *data) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  struct ble_gap_conn_desc desc;
  if (ble_gap_conn_find(bt_link_get_conn_handle(), &desc) != 0 || !prv_is_bonded(&desc)) {
    return;
  }

  bt_link_copy_peer_name(name, sizeof(name));
  bt_bonding_set_peer_name(&desc.peer_id_addr, name);
  pbl_wire_publish(&bt_peer_name_chan, nullptr);
}

static void prv_peer_name_cb(uint16_t conn_handle, const char *name) {
  bool changed = false;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (conn_handle == s_conn_handle && strcmp(s_peer_name, name) != 0) {
    strncpy(s_peer_name, name, sizeof(s_peer_name) - 1);
    s_peer_name[sizeof(s_peer_name) - 1] = '\0';
    changed = true;
  }
  pbl_mutex_unlock(&s_lock);

  /* The name goes to flash, not from the host task. */
  if (changed) {
    (void)pbl_sys_work_call(prv_peer_name_changed_cb, nullptr);
  }
}

void bt_link_read_peer_name(void) {
  const uint16_t conn_handle = bt_link_get_conn_handle();

  if (conn_handle != BLE_HS_CONN_HANDLE_NONE) {
    pbl_bt_gapc_read_name(conn_handle, prv_peer_name_cb);
  }
}

void bt_link_copy_peer_name(char *name, size_t size) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  strncpy(name, s_peer_name, size);
  name[size - 1] = '\0';
  pbl_mutex_unlock(&s_lock);
}

void bt_link_handle_bond_added(void) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  prv_update_gateway();
  pbl_mutex_unlock(&s_lock);

  bt_link_read_peer_name();
}

void bt_link_handle_bond_deleted(void) {
  uint16_t conn_handle = BLE_HS_CONN_HANDLE_NONE;
  struct ble_gap_conn_desc desc;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_is_gateway && ble_gap_conn_find(s_conn_handle, &desc) == 0 && !prv_is_bonded(&desc)) {
    /* The disconnection that follows is no longer the gateway's. */
    conn_handle = s_conn_handle;
    s_is_gateway = false;
    bt_gateway_disconnected();
  }
  pbl_mutex_unlock(&s_lock);

  if (conn_handle != BLE_HS_CONN_HANDLE_NONE) {
    (void)ble_gap_terminate(conn_handle, BLE_ERR_REM_USER_CONN_TERM);
  }
}
