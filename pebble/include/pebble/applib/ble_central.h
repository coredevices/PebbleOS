/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/util/uuid.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup BLECentral
//!
//! \brief Connect to Bluetooth Low Energy accessories
//!
//! The BLECentral API lets an app or a worker connect to Bluetooth Low Energy accessories
//! itself, without the phone: heart rate straps, cycling and running sensors, thermometers,
//! vehicle keys, and anything else that offers GATT services.
//!
//! The app scans for accessories that advertise a service or a name, connects to one, finds the
//! characteristics it needs, then reads, writes and subscribes to them. Everything is
//! asynchronous: each request that returns \ref BLECentralResultOk is answered exactly once, by
//! a handler, also when the accessory goes away.
//!
//! The watch neither pairs nor bonds with accessories: what needs an encrypted link is out of
//! reach, and an accessory never gets to what the phone has. A scan stops by itself after at
//! most a minute, and every connection of an app or worker is dropped when it exits.
//!
//! Check \ref ble_central_is_supported() first: not every watch can connect to accessories.
//!
//! @code{.c}
//! static const Uuid s_hr_service = BLE_SIG_UUID(0x180D);
//! static const Uuid s_hr_measurement = BLE_SIG_UUID(0x2A37);
//!
//! static void prv_scan_report(const BLEScanReport *report, void *context) {
//!   ble_central_scan_stop();
//!   ble_central_connect(&report->address, 0, BLECentralPriorityBalanced, &s_conn);
//! }
//!
//! static void prv_connected(BLEConnection conn, BLECentralResult result, void *context) {
//!   if (result == BLECentralResultOk) {
//!     ble_central_discover(conn, &s_hr_service, &s_hr_measurement, 1);
//!   }
//! }
//!
//! static void prv_discovered(BLEConnection conn, BLECentralResult result,
//!                            const BLECharacteristic *chrs, uint8_t num, void *context) {
//!   if (result == BLECentralResultOk && chrs[0].value_handle != 0) {
//!     ble_central_subscribe(conn, &chrs[0], true);
//!   }
//! }
//!
//! static void prv_notified(BLEConnection conn, uint16_t handle, const uint8_t *data,
//!                          uint16_t length, void *context) {
//!   const uint16_t bpm = (data[0] & 1) ? (data[1] | (data[2] << 8)) : data[1];
//!   ...
//! }
//!
//! ble_central_set_handlers((BLECentralHandlers){
//!   .scan_report = prv_scan_report,
//!   .connected = prv_connected,
//!   .discovered = prv_discovered,
//!   .notified = prv_notified,
//! }, nullptr);
//! ble_central_scan_start(&(BLEScanFilter){
//!   .service_uuids = &s_hr_service,
//!   .num_service_uuids = 1,
//! });
//! @endcode
//! @{

//! A UUID of the Bluetooth SIG, such as 0x180D for heart rate, as a full \ref Uuid.
#define BLE_SIG_UUID(value)                                                                     \
  UuidMake(0x00, 0x00, (uint8_t)((value) >> 8), (uint8_t)(value), 0x00, 0x00, 0x10, 0x00, 0x80, \
           0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB)

//! Advertising data type: flags.
#define BLE_AD_TYPE_FLAGS 0x01
//! Advertising data type: some of the 16-bit service UUIDs.
#define BLE_AD_TYPE_SERVICE_UUIDS16_INCOMPLETE 0x02
//! Advertising data type: all the 16-bit service UUIDs.
#define BLE_AD_TYPE_SERVICE_UUIDS16 0x03
//! Advertising data type: some of the 128-bit service UUIDs.
#define BLE_AD_TYPE_SERVICE_UUIDS128_INCOMPLETE 0x06
//! Advertising data type: all the 128-bit service UUIDs.
#define BLE_AD_TYPE_SERVICE_UUIDS128 0x07
//! Advertising data type: the start of the name.
#define BLE_AD_TYPE_NAME_SHORT 0x08
//! Advertising data type: the name.
#define BLE_AD_TYPE_NAME 0x09
//! Advertising data type: transmit power, in dBm.
#define BLE_AD_TYPE_TX_POWER 0x0A
//! Advertising data type: service data with a 16-bit UUID.
#define BLE_AD_TYPE_SERVICE_DATA16 0x16
//! Advertising data type: manufacturer specific data.
#define BLE_AD_TYPE_MANUFACTURER_DATA 0xFF

//! Characteristic property: it can be read.
#define BLE_CHARACTERISTIC_PROPERTY_READ 0x02
//! Characteristic property: it can be written without a response.
#define BLE_CHARACTERISTIC_PROPERTY_WRITE_WITHOUT_RESPONSE 0x04
//! Characteristic property: it can be written.
#define BLE_CHARACTERISTIC_PROPERTY_WRITE 0x08
//! Characteristic property: it notifies its value.
#define BLE_CHARACTERISTIC_PROPERTY_NOTIFY 0x10
//! Characteristic property: it indicates its value.
#define BLE_CHARACTERISTIC_PROPERTY_INDICATE 0x20

//! Most services a scan filters on.
#define BLE_SCAN_MAX_SERVICE_UUIDS 4
//! Longest name prefix a scan filters on, in bytes.
#define BLE_SCAN_MAX_NAME_PREFIX 20
//! Most characteristics found at once.
#define BLE_DISCOVER_MAX_CHARACTERISTICS 8
//! Longest value written at once, in bytes.
#define BLE_WRITE_MAX_LENGTH 512

//! The outcome of a request.
typedef enum {
  //! Done, or under way: a handler tells the rest.
  BLECentralResultOk = 0,
  //! This watch cannot connect to accessories.
  BLECentralResultErrorNotSupported,
  //! An argument is invalid.
  BLECentralResultErrorInvalidArgs,
  //! Busy: another app or worker scans, or too much is under way. Try again later.
  BLECentralResultErrorBusy,
  //! Out of connections or memory.
  BLECentralResultErrorNoResources,
  //! The connection is not (yet) up, or is gone.
  BLECentralResultErrorNotConnected,
  //! Bluetooth is off.
  BLECentralResultErrorBluetoothOff,
  //! The accessory did not answer in time.
  BLECentralResultErrorTimeout,
  //! No such connection, or the accessory has no such service.
  BLECentralResultErrorNotFound,
  //! Stopped before it was done, as asked.
  BLECentralResultErrorCancelled,
  //! Something else failed.
  BLECentralResultErrorUnknown,
  //! The user did not allow this app Bluetooth, in the phone app.
  BLECentralResultErrorPermissionDenied,
  //! The accessory refused, with the ATT error code added to this value, e.g.
  //! BLECentralResultAttErrorBase + 0x03 when it may not be written.
  BLECentralResultAttErrorBase = 0x100,
} BLECentralResult;

//! How often the watch and an accessory meet: the faster, the more power it takes.
typedef enum {
  //! Every 30 to 50 ms, for transfers.
  BLECentralPriorityHigh,
  //! Every 100 to 150 ms.
  BLECentralPriorityBalanced,
  //! Every 300 to 500 ms, and the accessory may skip some: for slow sensors.
  BLECentralPriorityLowPower,
} BLECentralPriority;

//! The address of an accessory.
typedef struct {
  //! Its bytes, the least significant first, as on the air.
  uint8_t octets[6];
  //! Whether it is a random address, rather than a public one.
  bool is_random;
} BLEAddress;

//! A connection, 0 for none. Ids are not used again.
typedef uint32_t BLEConnection;

//! What a scan looks for.
typedef struct {
  //! Services one of which an advertisement lists; nullptr for any.
  const Uuid *service_uuids;
  //! Number of service_uuids, at most BLE_SCAN_MAX_SERVICE_UUIDS.
  uint8_t num_service_uuids;
  //! Start of the name an advertisement gives, nullptr for any.
  const char *name_prefix;
  //! Whether to ask accessories for their scan responses, which costs power.
  bool active;
  //! Whether to report each accessory once only.
  bool filter_duplicates;
  //! How long to scan, in ms, 0 for the most, a minute.
  uint32_t duration_ms;
} BLEScanFilter;

//! An advertisement, or the answer to a scan.
typedef struct {
  //! Who advertised.
  BLEAddress address;
  //! Received signal strength, in dBm.
  int8_t rssi;
  //! Whether it takes connections.
  bool connectable;
  //! Whether it answers a scan, rather than being an advertisement.
  bool scan_response;
  //! The advertising data structures: see ble_ad_find().
  const uint8_t *data;
  //! Length of data.
  uint8_t data_length;
} BLEScanReport;

//! A characteristic found by ble_central_discover().
typedef struct {
  //! Handle of its value, 0 if the service does not have it.
  uint16_t value_handle;
  //! Handle of its configuration descriptor, 0 if it neither notifies nor indicates.
  uint16_t cccd_handle;
  //! Its BLE_CHARACTERISTIC_PROPERTY_ flags.
  uint8_t properties;
} BLECharacteristic;

//! A scan found an accessory.
typedef void (*BLEScanReportHandler)(const BLEScanReport *report, void *context);
//! A scan stopped: BLECentralResultOk if asked to, BLECentralResultErrorTimeout when its time
//! ran out.
typedef void (*BLEScanStoppedHandler)(BLECentralResult result, void *context);
//! Connecting ended. Unless result is BLECentralResultOk, the connection is gone.
typedef void (*BLEConnectedHandler)(BLEConnection conn, BLECentralResult result, void *context);
//! The connection is gone. reason is the Bluetooth one, 0 if unknown, among which:
//! 0x08, the accessory stopped answering, as when out of range;
//! 0x13, the accessory ended the connection;
//! 0x16, the app or the watch ended it;
//! 0x3E, the connection could not be made after all.
typedef void (*BLEDisconnectedHandler)(BLEConnection conn, uint8_t reason, void *context);
//! A discovery ended. The characteristics are in the order asked for.
typedef void (*BLEDiscoveredHandler)(BLEConnection conn, BLECentralResult result,
                                     const BLECharacteristic *characteristics,
                                     uint8_t num_characteristics, void *context);
//! A read was answered, with the value if result is BLECentralResultOk.
typedef void (*BLEReadHandler)(BLEConnection conn, uint16_t value_handle, BLECentralResult result,
                               const uint8_t *data, uint16_t length, void *context);
//! A write, or a subscription, was answered.
typedef void (*BLEWrittenHandler)(BLEConnection conn, uint16_t handle, BLECentralResult result,
                                  void *context);
//! The accessory notified or indicated a value.
typedef void (*BLENotifiedHandler)(BLEConnection conn, uint16_t value_handle, const uint8_t *data,
                                   uint16_t length, void *context);
//! The most that is written without a response at once changed: mtu less 3 bytes.
typedef void (*BLEMtuChangedHandler)(BLEConnection conn, uint16_t mtu, void *context);

//! The handlers of an app or worker; any may be nullptr.
typedef struct {
  BLEScanReportHandler scan_report;
  BLEScanStoppedHandler scan_stopped;
  BLEConnectedHandler connected;
  BLEDisconnectedHandler disconnected;
  BLEDiscoveredHandler discovered;
  BLEReadHandler read;
  BLEWrittenHandler written;
  BLEWrittenHandler subscribed;
  BLENotifiedHandler notified;
  BLEMtuChangedHandler mtu_changed;
} BLECentralHandlers;

//! Tell whether this watch can connect to accessories.
//! @return true if it can
bool ble_central_is_supported(void);

//! Start using the API, with the handlers to call. Call it first; calling it again replaces
//! the handlers. An app needs the user's permission, asked by the phone app for apps that declare
//! "Bluetooth" in usesPermissions. Withdrawn, the scan stops and the connections drop, as the
//! handlers tell, and scanning and connecting are refused.
//! @param handlers The handlers
//! @param context Passed to them
//! @return BLECentralResultOk, BLECentralResultErrorNotSupported, or
//! BLECentralResultErrorPermissionDenied
BLECentralResult ble_central_set_handlers(BLECentralHandlers handlers, void *context);

//! Stop using the API: stop scanning, and drop every connection. No handler is called after
//! this returns. Done by itself when the app or worker exits.
void ble_central_release(void);

//! Scan for accessories. Scanning again replaces the scan.
//! @param filter What to look for
//! @return BLECentralResultOk, then scan_report for each accessory and scan_stopped at the end;
//! BLECentralResultErrorBusy while another app or worker scans, or
//! BLECentralResultErrorPermissionDenied
BLECentralResult ble_central_scan_start(const BLEScanFilter *filter);

//! Stop scanning.
//! @return BLECentralResultOk, then scan_stopped, or BLECentralResultErrorInvalidArgs if it does
//! not scan
BLECentralResult ble_central_scan_stop(void);

//! Connect to an accessory. Connections are made one at a time, the scan pausing meanwhile.
//! @param address Its address, as a scan reported it
//! @param timeout_ms How long to try, 0 for the most, 10 s
//! @param priority What the connection costs
//! @param[out] conn The connection, for the handlers
//! @return BLECentralResultOk, then connected, or BLECentralResultErrorPermissionDenied
BLECentralResult ble_central_connect(const BLEAddress *address, uint32_t timeout_ms,
                                     BLECentralPriority priority, BLEConnection *conn);

//! Disconnect, or stop connecting.
//! @return BLECentralResultOk, then disconnected, or connected with
//! BLECentralResultErrorCancelled if it was not connected yet
BLECentralResult ble_central_disconnect(BLEConnection conn);

//! Change what a connection costs. The accessory may refuse.
BLECentralResult ble_central_set_priority(BLEConnection conn, BLECentralPriority priority);

//! Find a service of the accessory, and characteristics of it.
//! @param conn The connection
//! @param service The service, its first instance
//! @param characteristics The characteristics
//! @param num_characteristics How many, 1 to BLE_DISCOVER_MAX_CHARACTERISTICS
//! @return BLECentralResultOk, then discovered
BLECentralResult ble_central_discover(BLEConnection conn, const Uuid *service,
                                      const Uuid *characteristics, uint8_t num_characteristics);

//! Read the value of a characteristic: as much as fits in one packet.
//! @return BLECentralResultOk, then read
BLECentralResult ble_central_read(BLEConnection conn, uint16_t value_handle);

//! Write the value of a characteristic, and wait for the accessory to answer. Writes keep their
//! order.
//! @param conn The connection
//! @param value_handle Its value
//! @param data The value, which is copied
//! @param length Its length, 1 to BLE_WRITE_MAX_LENGTH
//! @return BLECentralResultOk, then written
BLECentralResult ble_central_write(BLEConnection conn, uint16_t value_handle, const void *data,
                                   uint16_t length);

//! Write the value of a characteristic, without an answer from the accessory.
//! @param length Its length, at most what ble_central_get_mtu() gives less 3 bytes
//! @return BLECentralResultOk, then written once it is sent
BLECentralResult ble_central_write_without_response(BLEConnection conn, uint16_t value_handle,
                                                    const void *data, uint16_t length);

//! Subscribe to what a characteristic notifies, or indicates if it does not notify, or
//! unsubscribe.
//! @param conn The connection
//! @param characteristic As ble_central_discover() found it
//! @param enable Whether to subscribe
//! @return BLECentralResultOk, then subscribed; values follow with notified
BLECentralResult ble_central_subscribe(BLEConnection conn, const BLECharacteristic *characteristic,
                                       bool enable);

//! Get the ATT MTU of a connection.
//! @return The MTU, or 0 if it is not connected
uint16_t ble_central_get_mtu(BLEConnection conn);

//! Find a structure in advertising data.
//! @param data The data, as a scan reported it
//! @param length Its length
//! @param type The type of the structure, a BLE_AD_TYPE_
//! @param[out] out_length The length of what it holds
//! @return What it holds, or nullptr if there is none
const uint8_t *ble_ad_find(const uint8_t *data, size_t length, uint8_t type, uint8_t *out_length);

//!   @} // end addtogroup BLECentral
//! @} // end addtogroup Foundation
