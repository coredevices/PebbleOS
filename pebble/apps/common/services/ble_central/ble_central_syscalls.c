/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/ble_central.h>
#include <pebble/syscalls.h>

/* Defined here, as apps subscribe to it also on watches without the service. */
PBL_WIRE_USER_CHANNEL_DEFINE(ble_central_chan);

/* Built without the service, every call says it is not supported. */

PBL_SYSCALL(bool, sys_ble_central_is_supported) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_is_supported();
#else
  return false;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_open) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_open(pebble_task_get_current());
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(void, sys_ble_central_close) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  ble_central_service_close(pebble_task_get_current());
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_scan_start, (IN, const BLECentralScanRequest *, req)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_scan_start(pebble_task_get_current(), req);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_scan_stop) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_scan_stop(pebble_task_get_current());
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_connect, (IN, const BLEAddress *, addr),
            (VAL, uint32_t, timeout_ms), (VAL, uint32_t, priority), (OUT, BLEConnection *, conn)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_connect(pebble_task_get_current(), addr, timeout_ms,
                                     (BLECentralPriority)priority, conn);
#else
  *conn = 0U;
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_disconnect, (VAL, BLEConnection, conn)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_disconnect(pebble_task_get_current(), conn);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_set_priority, (VAL, BLEConnection, conn),
            (VAL, uint32_t, priority)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_set_priority(pebble_task_get_current(), conn,
                                          (BLECentralPriority)priority);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_discover, (VAL, BLEConnection, conn),
            (IN, const Uuid *, service), (IN_ARRAY, const Uuid *, chrs, num_chrs),
            (VAL, uint32_t, num_chrs)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  if (num_chrs > BLE_DISCOVER_MAX_CHARACTERISTICS) {
    return BLECentralResultErrorInvalidArgs;
  }
  return ble_central_service_discover(pebble_task_get_current(), conn, service, chrs,
                                      (uint8_t)num_chrs);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_read, (VAL, BLEConnection, conn), (VAL, uint32_t, handle)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  if (handle > UINT16_MAX) {
    return BLECentralResultErrorInvalidArgs;
  }
  return ble_central_service_read(pebble_task_get_current(), conn, (uint16_t)handle);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_write, (VAL, BLEConnection, conn), (VAL, uint32_t, handle),
            (IN_BUF, const void *, data, len), (VAL, uint32_t, len), (VAL, bool, with_rsp)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  if (handle > UINT16_MAX || len > BLE_WRITE_MAX_LENGTH) {
    return BLECentralResultErrorInvalidArgs;
  }
  return ble_central_service_write(pebble_task_get_current(), conn, (uint16_t)handle, data,
                                   (uint16_t)len, with_rsp);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_subscribe, (VAL, BLEConnection, conn),
            (VAL, uint32_t, cccd_handle), (VAL, uint32_t, value)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  if (cccd_handle > UINT16_MAX || value > UINT16_MAX) {
    return BLECentralResultErrorInvalidArgs;
  }
  return ble_central_service_subscribe(pebble_task_get_current(), conn, (uint16_t)cccd_handle,
                                       (uint16_t)value);
#else
  return BLECentralResultErrorNotSupported;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_get_mtu, (VAL, BLEConnection, conn)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_get_mtu(pebble_task_get_current(), conn);
#else
  return 0U;
#endif
}

PBL_SYSCALL(uint32_t, sys_ble_central_pop_event, (OUT_BUF, void *, buf, size),
            (VAL, uint32_t, size), (OUT, uint32_t *, dropped)) {
#ifdef CONFIG_SERVICE_BLE_CENTRAL
  return ble_central_service_pop_event(pebble_task_get_current(), buf, size, dropped);
#else
  *dropped = 0U;
  return 0U;
#endif
}
