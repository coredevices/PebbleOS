/* SPDX-FileCopyrightText: 2026 Scott Harrison */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <host/ble_hs.h>
#include <host/ble_uuid.h>

/**
 * @defgroup bluetooth_central Central
 * @ingroup bluetooth
 * @brief Connections the device makes itself, to accessories: heart rate straps, sensors,
 * vehicle keys.
 *
 * Clients scan for advertising accessories, connect to them and use their GATT services: they
 * find a service and its characteristics, read and write them and subscribe to them. The phone's
 * connection is not theirs, nor does an accessory get what the phone has (see
 * pbl_bt_gap_is_central()): it is not paired with nor bonded to.
 *
 * One client scans at a time, and the device makes one connection at a time: the others wait
 * their turn. Scanning pauses while the device connects. A connection is told by an id that is
 * never used again, which stays valid until its client is told it is down.
 *
 * Each connection runs its GATT operations one at a time, apart from the other connections:
 * an accessory that is slow to answer holds up only its own client.
 *
 * The functions may be called from any thread. They return 0 or a negative errno. The events
 * are given on the host task. A status in an event is 0, the ATT error the accessory answered
 * with (positive, @c BLE_ATT_ERR_*), or a negative errno.
 * @{
 */

/** @brief Most service UUIDs a scan is filtered on. */
#define PBL_BT_CENTRAL_MAX_SCAN_UUIDS 4U

/** @brief Longest name prefix a scan is filtered on, in bytes. */
#define PBL_BT_CENTRAL_MAX_NAME_PREFIX 20U

/** @brief Most characteristics found at once. */
#define PBL_BT_CENTRAL_MAX_DISCOVER_CHRS 8U

/** @brief Longest value written at once, in bytes. */
#define PBL_BT_CENTRAL_MAX_WRITE_LEN 512U

/** @brief How often the device and an accessory meet: what a connection costs. */
enum pbl_bt_central_conn_priority {
  /** Every 30 to 50 ms, for transfers. */
  PBL_BT_CENTRAL_CONN_PRIORITY_HIGH,
  /** Every 100 to 150 ms. */
  PBL_BT_CENTRAL_CONN_PRIORITY_BALANCED,
  /** Every 300 to 500 ms, and the accessory may skip some, for slow sensors. */
  PBL_BT_CENTRAL_CONN_PRIORITY_LOW_POWER,
};

/** @brief What a scan looks for. */
struct pbl_bt_central_scan_params {
  /** Services one of which an advertisement lists; none for any. */
  ble_uuid_any_t uuids[PBL_BT_CENTRAL_MAX_SCAN_UUIDS];
  /** Number of @c uuids. */
  uint8_t num_uuids;
  /** Start of the name an advertisement gives, NUL terminated; empty for any. */
  char name_prefix[PBL_BT_CENTRAL_MAX_NAME_PREFIX + 1U];
  /** Whether to ask accessories for their scan responses, which costs power. */
  bool active;
  /** Whether to report an accessory once only, rather than each time it advertises. */
  bool filter_duplicates;
  /** How long to scan, in ms, at most @c CONFIG_BT_CENTRAL_SCAN_MAX_DURATION_S; 0 for that. */
  uint32_t duration_ms;
};

/** @brief A characteristic found by pbl_bt_central_discover(). */
struct pbl_bt_central_chr {
  /** Handle of its value, 0 if the service does not have the characteristic. */
  uint16_t val_handle;
  /** Handle of its Client Characteristic Configuration descriptor, 0 if it has none. */
  uint16_t cccd_handle;
  /** Its properties (@c BLE_GATT_CHR_PROP_*). */
  uint8_t properties;
};

/** @brief What happened. */
enum pbl_bt_central_event_type {
  /** An accessory advertised, or answered a scan: @c scan. */
  PBL_BT_CENTRAL_EVENT_SCAN_REPORT,
  /**
   * The scan ended: @c status is 0 when stopped, @c -ETIMEDOUT when its time ran out, or what
   * failed.
   */
  PBL_BT_CENTRAL_EVENT_SCAN_STOPPED,
  /** Connecting ended: @c status is 0 if the accessory is connected, @c conn is gone otherwise. */
  PBL_BT_CENTRAL_EVENT_CONNECTED,
  /** The connection is down: @c reason. @c conn is gone. */
  PBL_BT_CENTRAL_EVENT_DISCONNECTED,
  /** The ATT MTU changed: @c mtu. */
  PBL_BT_CENTRAL_EVENT_MTU,
  /** A discovery ended: @c status, -ENOENT if the accessory has no such service, and @c disc. */
  PBL_BT_CENTRAL_EVENT_DISCOVERED,
  /** A read was answered: @c status, and @c value if it is 0. */
  PBL_BT_CENTRAL_EVENT_READ,
  /** A write was answered: @c status and @c value.handle. */
  PBL_BT_CENTRAL_EVENT_WRITTEN,
  /** A subscription was answered: @c status and @c value.handle. */
  PBL_BT_CENTRAL_EVENT_SUBSCRIBED,
  /** The accessory notified or indicated a value: @c value. */
  PBL_BT_CENTRAL_EVENT_NOTIFIED,
};

/** @brief An event. */
struct pbl_bt_central_event {
  /** What happened, which tells the members that hold the rest. */
  enum pbl_bt_central_event_type type;
  /** Connection, 0 for the scan events. */
  uint32_t conn;
  /** Outcome, see the type. */
  int status;
  union {
    /** An advertisement or scan response. */
    struct {
      /** Address of the accessory. */
      ble_addr_t addr;
      /** Received signal strength, in dBm. */
      int8_t rssi;
      /** Whether the accessory takes connections. */
      bool connectable;
      /** Whether it is a scan response rather than an advertisement. */
      bool scan_rsp;
      /** Advertising data structures, valid during the call. */
      const uint8_t *data;
      /** Length of @c data. */
      uint8_t len;
    } scan;
    /** Why the connection went down, a code of the host (@c BLE_HS_*). */
    int reason;
    /** The new ATT MTU. */
    uint16_t mtu;
    /** What a discovery found. */
    struct {
      /** The characteristics, in the order they were asked for, valid during the call. */
      const struct pbl_bt_central_chr *chrs;
      /** Number of characteristics. */
      uint8_t num_chrs;
    } disc;
    /** A value, or the characteristic an operation was about. */
    struct {
      /** Handle of the characteristic value. */
      uint16_t handle;
      /** Whether the accessory indicated it, rather than notified. */
      bool indication;
      /** The value, valid during the call; @c nullptr if there is none. */
      const uint8_t *data;
      /** Length of @c data. */
      uint16_t len;
    } value;
  };
};

struct pbl_bt_central_client;

/**
 * @brief Takes an event, on the host task.
 *
 * @param client The client.
 * @param event Event, valid during the call only.
 */
typedef void (*pbl_bt_central_event_fn_t)(struct pbl_bt_central_client *client,
                                          const struct pbl_bt_central_event *event);

/** @brief A client: whoever scans and connects, as an application. */
struct pbl_bt_central_client {
  /** Takes its events. */
  pbl_bt_central_event_fn_t fn;
  /** For the client. */
  void *user_data;
  /** @cond INTERNAL_HIDDEN */
  bool active;
  /** @endcond */
};

/**
 * @brief Tell whether the device can make connections at all.
 *
 * @return false if the controller or the configuration cannot.
 */
bool pbl_bt_central_is_supported(void);

/**
 * @brief Start using the subsystem.
 *
 * @param client Client, with its function set, which has to stay valid until
 * pbl_bt_central_client_release().
 * @retval 0 Done.
 * @retval -EALREADY The client was added already.
 * @retval -ENOTSUP The device cannot make connections.
 */
int pbl_bt_central_client_add(struct pbl_bt_central_client *client);

/**
 * @brief Stop using the subsystem: stop the client's scan, and drop its connections.
 *
 * Nothing more is told to the client once this returns, but for an event that is being given.
 * Releasing a client that was not added does nothing.
 *
 * @param client Client.
 */
void pbl_bt_central_client_release(struct pbl_bt_central_client *client);

/**
 * @brief Stop the client's scan, and disconnect or stop making each of its connections.
 *
 * Unlike pbl_bt_central_client_release(), the client keeps using the subsystem and is told of
 * each as usual.
 *
 * @param client Client.
 */
void pbl_bt_central_client_stop(struct pbl_bt_central_client *client);

/**
 * @brief Scan for accessories.
 *
 * Only advertisements that pass the filters are reported, and the scan responses of accessories
 * whose advertisements passed lately. Scanning again replaces the client's scan.
 *
 * @param client Client.
 * @param params What to look for.
 * @retval 0 Scanning, or about to: reports follow, then @c PBL_BT_CENTRAL_EVENT_SCAN_STOPPED.
 * @retval -EINVAL Invalid parameters.
 * @retval -EBUSY Another client scans.
 * @retval -ENOTCONN Bluetooth is off.
 */
int pbl_bt_central_scan_start(struct pbl_bt_central_client *client,
                              const struct pbl_bt_central_scan_params *params);

/**
 * @brief Stop the client's scan.
 *
 * @retval 0 Stopping: @c PBL_BT_CENTRAL_EVENT_SCAN_STOPPED follows.
 * @retval -EALREADY The client does not scan.
 */
int pbl_bt_central_scan_stop(struct pbl_bt_central_client *client);

/**
 * @brief Connect to an accessory.
 *
 * @param client Client.
 * @param addr Address of the accessory, as a scan reported it.
 * @param timeout_ms How long to try, from the time it is the connection's turn; 0 for the most,
 * @c CONFIG_BT_CENTRAL_CONNECT_MAX_TIMEOUT_MS.
 * @param priority What the connection costs.
 * @param[out] conn The connection.
 * @retval 0 Connecting: @c PBL_BT_CENTRAL_EVENT_CONNECTED follows.
 * @retval -EINVAL Invalid parameters.
 * @retval -EALREADY The client is connected or connecting to it already.
 * @retval -ENOMEM The client has as many connections as it may, or the device has.
 * @retval -ENOTCONN Bluetooth is off.
 */
int pbl_bt_central_connect(struct pbl_bt_central_client *client, const ble_addr_t *addr,
                           uint32_t timeout_ms, enum pbl_bt_central_conn_priority priority,
                           uint32_t *conn);

/**
 * @brief Disconnect, or stop connecting.
 *
 * @retval 0 Disconnecting: @c PBL_BT_CENTRAL_EVENT_DISCONNECTED follows, or
 * @c PBL_BT_CENTRAL_EVENT_CONNECTED with @c -ECANCELED if it was not connected yet.
 * @retval -ENOENT No such connection of the client.
 */
int pbl_bt_central_disconnect(struct pbl_bt_central_client *client, uint32_t conn);

/**
 * @brief Change what a connection costs.
 *
 * @retval 0 Asked for: the accessory may refuse.
 * @retval -EINVAL Invalid priority.
 * @retval -ENOTCONN Not connected.
 * @retval -ENOENT No such connection of the client.
 */
int pbl_bt_central_set_priority(struct pbl_bt_central_client *client, uint32_t conn,
                                enum pbl_bt_central_conn_priority priority);

/**
 * @brief Find a service of the accessory and characteristics of it.
 *
 * @param client Client.
 * @param conn Connection.
 * @param svc_uuid The service; its first instance is used.
 * @param chr_uuids The characteristics, which are copied.
 * @param num_chrs Number of characteristics, 1 to @ref PBL_BT_CENTRAL_MAX_DISCOVER_CHRS.
 * @retval 0 Queued: @c PBL_BT_CENTRAL_EVENT_DISCOVERED follows.
 * @retval -EINVAL Invalid parameters.
 * @retval -ENOTCONN Not connected.
 * @retval -ENOENT No such connection of the client.
 * @retval -EBUSY As many operations are queued as may be.
 * @retval -ENOMEM Out of memory.
 */
int pbl_bt_central_discover(struct pbl_bt_central_client *client, uint32_t conn,
                            const ble_uuid_any_t *svc_uuid, const ble_uuid_any_t *chr_uuids,
                            uint8_t num_chrs);

/**
 * @brief Read the value of a characteristic, as much as fits in one answer.
 *
 * @retval 0 Queued: @c PBL_BT_CENTRAL_EVENT_READ follows.
 * @retval -EINVAL Invalid handle.
 * @retval -ENOTCONN, -ENOENT, -EBUSY, -ENOMEM See pbl_bt_central_discover().
 */
int pbl_bt_central_read(struct pbl_bt_central_client *client, uint32_t conn, uint16_t handle);

/**
 * @brief Write the value of a characteristic.
 *
 * Writes keep their order, with or without a response.
 *
 * @param client Client.
 * @param conn Connection.
 * @param handle Handle of the value.
 * @param data The value, which is copied.
 * @param len Its length, 1 to @ref PBL_BT_CENTRAL_MAX_WRITE_LEN; at most the ATT MTU less 3
 * without a response.
 * @param with_rsp Whether the accessory answers it.
 * @retval 0 Queued: @c PBL_BT_CENTRAL_EVENT_WRITTEN follows, once the accessory answered or,
 * without a response, once the stack took the value.
 * @retval -EINVAL Invalid handle or length.
 * @retval -ENOTCONN, -ENOENT, -EBUSY, -ENOMEM See pbl_bt_central_discover().
 */
int pbl_bt_central_write(struct pbl_bt_central_client *client, uint32_t conn, uint16_t handle,
                         const void *data, uint16_t len, bool with_rsp);

/**
 * @brief Subscribe to the notifications or the indications of a characteristic, or unsubscribe.
 *
 * @param client Client.
 * @param conn Connection.
 * @param cccd_handle Handle of its Client Characteristic Configuration descriptor.
 * @param value What to ask for: @c BLE_GATT_CCCD_NOTIFY, @c BLE_GATT_CCCD_INDICATE, or 0.
 * @retval 0 Queued: @c PBL_BT_CENTRAL_EVENT_SUBSCRIBED follows, with @p cccd_handle.
 * @retval -EINVAL Invalid handle or value.
 * @retval -ENOTCONN, -ENOENT, -EBUSY, -ENOMEM See pbl_bt_central_discover().
 */
int pbl_bt_central_subscribe(struct pbl_bt_central_client *client, uint32_t conn,
                             uint16_t cccd_handle, uint16_t value);

/**
 * @brief Get the ATT MTU of a connection.
 *
 * @return The MTU, or 0 if not connected.
 */
uint16_t pbl_bt_central_get_mtu(struct pbl_bt_central_client *client, uint32_t conn);

/**
 * @brief Find a structure of advertising data.
 *
 * @param data Advertising data.
 * @param len Its length.
 * @param type Type of the structure (@c BLE_HS_ADV_TYPE_*).
 * @param[out] out_len Length of what follows the type.
 * @return What follows the type, or @c nullptr if there is no such structure, or the data are
 * malformed before it.
 */
const uint8_t *pbl_bt_central_ad_find(const uint8_t *data, size_t len, uint8_t type,
                                      uint8_t *out_len);

/** @cond INTERNAL_HIDDEN */
void pbl_bt__central_init(void);
/** @endcond */

/** @} */
