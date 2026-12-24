/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/util/uuid.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/ble_central.h>
#include <pebble/core/pebble_tasks.h>

/**
 * @file
 * The accessories of apps and workers, over the Bluetooth central (pbl/bluetooth/central.h).
 *
 * Each process has a queue of events of its own, which it drains with
 * sys_ble_central_pop_event() when ble_central_chan tells it there is something. Room is kept
 * in the queue for the answers to what the process asked: those are never dropped, while
 * advertisements and notifications that come faster than the process takes them are.
 */

/** @brief Longest value an event carries, in bytes: an ATT MTU of 247 holds at most 246. */
#define BLE_CENTRAL_MAX_VALUE_LEN 256U

/** @brief What happened: the types of pbl/bluetooth/central.h. */
typedef enum {
  BLECentralEventScanReport,
  BLECentralEventScanStopped,
  BLECentralEventConnected,
  BLECentralEventDisconnected,
  BLECentralEventMtu,
  BLECentralEventDiscovered,
  BLECentralEventRead,
  BLECentralEventWritten,
  BLECentralEventSubscribed,
  BLECentralEventNotified,
} BLECentralEventType;

/** @brief An event, its data following it. */
typedef struct {
  /** Size of the record, data included. */
  uint16_t size;
  /** BLECentralEventType. */
  uint8_t type;
  /** BLE_CENTRAL_EVENT_FLAG_*. */
  uint8_t flags;
  /** BLECentralResult; the MTU for BLECentralEventMtu; the Bluetooth reason, or 0, for
   * BLECentralEventDisconnected. */
  uint32_t result;
  /** Connection. */
  uint32_t conn;
  /** Handle of a characteristic value or descriptor. */
  uint16_t handle;
  /** Length of the data. */
  uint16_t data_len;
  /** Scan reports: who, and how loud. */
  BLEAddress addr;
  int8_t rssi;
} BLECentralEventRecord;

#define BLE_CENTRAL_EVENT_FLAG_CONNECTABLE (1U << 0)
#define BLE_CENTRAL_EVENT_FLAG_SCAN_RSP    (1U << 1)
#define BLE_CENTRAL_EVENT_FLAG_INDICATION  (1U << 2)

/** @brief Largest record. */
#define BLE_CENTRAL_MAX_RECORD_SIZE (sizeof(BLECentralEventRecord) + BLE_CENTRAL_MAX_VALUE_LEN)

/** @brief What a scan looks for, as the syscall copies it. */
typedef struct {
  Uuid uuids[BLE_SCAN_MAX_SERVICE_UUIDS];
  uint8_t num_uuids;
  bool active;
  bool filter_duplicates;
  char name_prefix[BLE_SCAN_MAX_NAME_PREFIX + 1];
  uint32_t duration_ms;
} BLECentralScanRequest;

/** @brief Tells processes that they have events. */
extern struct pbl_wire_channel ble_central_chan;

bool ble_central_service_is_supported(void);
BLECentralResult ble_central_service_open(PebbleTask task);
void ble_central_service_close(PebbleTask task);
BLECentralResult ble_central_service_scan_start(PebbleTask task, const BLECentralScanRequest *req);
BLECentralResult ble_central_service_scan_stop(PebbleTask task);
BLECentralResult ble_central_service_connect(PebbleTask task, const BLEAddress *addr,
                                             uint32_t timeout_ms, BLECentralPriority priority,
                                             BLEConnection *conn);
BLECentralResult ble_central_service_disconnect(PebbleTask task, BLEConnection conn);
BLECentralResult ble_central_service_set_priority(PebbleTask task, BLEConnection conn,
                                                  BLECentralPriority priority);
BLECentralResult ble_central_service_discover(PebbleTask task, BLEConnection conn,
                                              const Uuid *service, const Uuid *chrs,
                                              uint8_t num_chrs);
BLECentralResult ble_central_service_read(PebbleTask task, BLEConnection conn, uint16_t handle);
BLECentralResult ble_central_service_write(PebbleTask task, BLEConnection conn, uint16_t handle,
                                           const void *data, uint16_t len, bool with_rsp);
BLECentralResult ble_central_service_subscribe(PebbleTask task, BLEConnection conn,
                                               uint16_t cccd_handle, uint16_t value);
uint16_t ble_central_service_get_mtu(PebbleTask task, BLEConnection conn);

/**
 * @brief Take the oldest event of a process.
 *
 * @param task The process.
 * @param[out] buf Where to copy it, at least BLE_CENTRAL_MAX_RECORD_SIZE bytes.
 * @param size Size of @p buf.
 * @param[out] dropped How many events were dropped before it, which is then reset.
 * @return Its size, or 0 if there is none.
 */
size_t ble_central_service_pop_event(PebbleTask task, void *buf, size_t size, uint32_t *dropped);

/** @brief Drop what a process that ends had. */
//! Stops what a process whose app lost the Bluetooth permission does: told by the app DB.
void ble_central_service_handle_permission_changed(const Uuid *uuid, bool granted);

void ble_central_service_process_cleanup(PebbleTask task);
