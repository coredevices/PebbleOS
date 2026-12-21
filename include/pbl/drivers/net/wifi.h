/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/**
 * @file
 * @brief Wi-Fi controller class
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/mutex.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_wifi Wi-Fi
 * @ingroup drivers
 * @brief Wi-Fi controllers that run the 802.11 MAC themselves
 *
 * A controller scans, joins a network as a station and moves Ethernet frames to and from it. It
 * does not authenticate: the frames of the key handshake reach the user next to the others,
 * told apart by their EtherType, and the user installs the keys it derives and then opens the
 * port.
 * @{
 */

/** @brief Length of a MAC address, in bytes. */
#define PBL_WIFI_ADDR_LEN 6U
/** @brief Longest network name, in bytes. */
#define PBL_WIFI_SSID_MAX 32U
/** @brief Length of the Ethernet header: destination, source and EtherType. */
#define PBL_WIFI_HDR_LEN 14U
/** @brief Largest payload of a frame, in bytes. */
#define PBL_WIFI_MTU 1500U
/** @brief Largest frame, in bytes. */
#define PBL_WIFI_FRAME_MAX (PBL_WIFI_HDR_LEN + PBL_WIFI_MTU)
/** @brief Longest key, in bytes. */
#define PBL_WIFI_KEY_MAX 32U
/** @brief Length of a receive sequence counter, in bytes. */
#define PBL_WIFI_SEQ_LEN 8U

/** @brief Authentication algorithm of the 802.11 authentication frames. */
enum pbl_wifi_auth {
  /** Open system, which WPA and WPA2 also use. */
  PBL_WIFI_AUTH_OPEN,
  /** Simultaneous authentication of equals. */
  PBL_WIFI_AUTH_SAE,
};

/** @brief Cipher suite. */
enum pbl_wifi_cipher {
  /** None. */
  PBL_WIFI_CIPHER_NONE,
  /** TKIP. */
  PBL_WIFI_CIPHER_TKIP,
  /** CCMP with a 128-bit key. */
  PBL_WIFI_CIPHER_CCMP,
  /** BIP-CMAC-128, for protected management frames. */
  PBL_WIFI_CIPHER_BIP_CMAC,
};

/** @brief A network found by a scan. */
struct pbl_wifi_bss {
  /** Address of the access point. */
  uint8_t bssid[PBL_WIFI_ADDR_LEN];
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Signal strength, in dBm. */
  int8_t rssi_dbm;
  /** Capability information field. */
  uint16_t capability;
  /** Information elements of the beacon or probe response, valid during the call. */
  const uint8_t *ies;
  /** Length of the information elements, in bytes. */
  size_t ies_len;
};

/** @brief What to scan for. */
struct pbl_wifi_scan_params {
  /** Network name to ask for, or NULL for every network. */
  const uint8_t *ssid;
  /** Length of the network name, in bytes. */
  size_t ssid_len;
};

/** @brief The network to join. */
struct pbl_wifi_connect_params {
  /** Network name. */
  const uint8_t *ssid;
  /** Length of the network name, in bytes. */
  size_t ssid_len;
  /** Address of the access point, or NULL for any with the name. */
  const uint8_t *bssid;
  /** Channel center frequency, in MHz, or 0 for any. */
  uint16_t freq_mhz;
  /** Authentication algorithm. */
  enum pbl_wifi_auth auth;
  /** Pairwise cipher, PBL_WIFI_CIPHER_NONE for an open network. */
  enum pbl_wifi_cipher pairwise;
  /** Group cipher. */
  enum pbl_wifi_cipher group;
  /** Whether management frames are protected. */
  bool mfp;
  /** Information elements of the association request: the RSN element, or NULL. */
  const uint8_t *ies;
  /** Length of the information elements, in bytes. */
  size_t ies_len;
};

/** @brief A key. */
struct pbl_wifi_key {
  /** Cipher. */
  enum pbl_wifi_cipher cipher;
  /** Key index. */
  uint8_t idx;
  /** Whether it is the pairwise key, of the access point, instead of a group key. */
  bool pairwise;
  /** Key. */
  const uint8_t *key;
  /** Length of the key, in bytes. */
  size_t key_len;
  /** Receive sequence counter the key starts from, least significant byte first, or NULL. */
  const uint8_t *seq;
};

/** @brief A piece of a frame to send. */
struct pbl_wifi_buf {
  /** Bytes. */
  const void *data;
  /** Number of bytes. */
  size_t len;
};

struct pbl_wifi;

/**
 * @brief What a controller tells its user.
 *
 * Called from the controller's thread or from an interrupt: no call to the controller from
 * within.
 */
struct pbl_wifi_callbacks {
  /** A frame is waiting for pbl_wifi_recv(). */
  void (*rx_ready)(const struct pbl_wifi *wifi, void *arg);
  /** A network was found by the scan in progress. */
  void (*scan_result)(const struct pbl_wifi *wifi, const struct pbl_wifi_bss *bss, void *arg);
  /** The scan ended, with 0 or a negative errno. */
  void (*scan_done)(const struct pbl_wifi *wifi, int status, void *arg);
  /**
   * The connection asked for was made, with status 0 and the address of the access point, or
   * was not, with a negative errno. The port is still closed.
   */
  void (*connected)(const struct pbl_wifi *wifi, int status, const uint8_t bssid[PBL_WIFI_ADDR_LEN],
                    void *arg);
  /** The connection ended, with the 802.11 reason code. */
  void (*disconnected)(const struct pbl_wifi *wifi, uint16_t reason, void *arg);
};

/**
 * @brief Driver operations. All but init, set_power_save, set_listen_interval and get_rssi are
 *        required.
 */
struct pbl_wifi_ops {
  /** Optional. Called once at boot, with the controller left off. */
  int (*init)(const struct pbl_wifi *wifi);
  /** Power the controller and bring it up as a station. */
  int (*start)(const struct pbl_wifi *wifi);
  /** Power the controller off. */
  int (*stop)(const struct pbl_wifi *wifi);
  /** Get the address of the started controller. */
  int (*get_addr)(const struct pbl_wifi *wifi, uint8_t addr[PBL_WIFI_ADDR_LEN]);
  /** Start a scan. */
  int (*scan)(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params);
  /** Start joining a network. */
  int (*connect)(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_params *params);
  /** Leave the network, with an 802.11 reason code. */
  int (*disconnect)(const struct pbl_wifi *wifi, uint16_t reason);
  /** Install a key of the connection. */
  int (*add_key)(const struct pbl_wifi *wifi, const struct pbl_wifi_key *key);
  /** Open or close the port: closed, only the frames of the key handshake pass. */
  int (*set_port)(const struct pbl_wifi *wifi, bool open);
  /** Queue a frame of @p len bytes given in pieces. -ENOBUFS without room. */
  int (*send)(const struct pbl_wifi *wifi, const struct pbl_wifi_buf *bufs, size_t num_bufs,
              size_t len);
  /** Copy the next frame out. Its length, -EAGAIN without one, -EMSGSIZE if it was dropped. */
  int (*recv)(const struct pbl_wifi *wifi, void *buf, size_t len);
  /** Optional. Let the radio sleep between beacons, or keep it on. */
  int (*set_power_save)(const struct pbl_wifi *wifi, bool enable);
  /** Optional. Set how many beacons apart the radio wakes in power save, 0 for the default. */
  int (*set_listen_interval)(const struct pbl_wifi *wifi, uint16_t beacons);
  /** Optional. Get the signal strength of the access point, in dBm. */
  int (*get_rssi)(const struct pbl_wifi *wifi, int8_t *rssi_dbm);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_wifi_state {
  struct pbl_mutex lock;
  const struct pbl_wifi_callbacks *cb;
  void *arg;
  bool started;
};
/** @endcond */

/** @brief Wi-Fi controller. */
struct pbl_wifi {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_wifi_ops *ops;
  /** Runtime state. */
  struct pbl_wifi_state *state;
};

/** @brief The board's Wi-Fi controller. */
extern const struct pbl_wifi *const WIFI;

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_wifi_class;
int pbl_wifi_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a Wi-Fi controller.
 *
 * @param sym Symbol of the controller.
 */
#define PBL_WIFI_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);    \
  static struct pbl_wifi_state sym##_wifi_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize the class part of a Wi-Fi controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_WIFI_INIT(sym, _name, _parent, _ops)                                           \
  {                                                                                        \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_wifi_dev_init, _parent, &pbl_wifi_class), \
    .ops = (_ops),                                                                         \
    .state = &sym##_wifi_state,                                                            \
  }

/**
 * @brief Set the callbacks of a stopped controller.
 *
 * @param wifi Controller.
 * @param cb Callbacks, which stay the caller's, or NULL.
 * @param arg Argument of the callbacks.
 * @return 0, or @c -EBUSY if the controller is started.
 */
int pbl_wifi_set_callbacks(const struct pbl_wifi *wifi, const struct pbl_wifi_callbacks *cb,
                           void *arg);

/**
 * @brief Power a controller and bring it up as a station.
 *
 * @param wifi Controller.
 * @return 0, @c -EALREADY if started, or another negative errno.
 */
int pbl_wifi_start(const struct pbl_wifi *wifi);

/**
 * @brief Power a controller off, which ends its connection.
 *
 * @param wifi Controller.
 * @return 0, @c -EALREADY if stopped, or another negative errno.
 */
int pbl_wifi_stop(const struct pbl_wifi *wifi);

/**
 * @brief Get the MAC address of a started controller.
 *
 * @param wifi Controller.
 * @param[out] addr Address.
 * @return 0, @c -ENETDOWN if stopped, or another negative errno.
 */
int pbl_wifi_get_addr(const struct pbl_wifi *wifi, uint8_t addr[PBL_WIFI_ADDR_LEN]);

/**
 * @brief Start a scan, whose networks and end reach the callbacks.
 *
 * @param wifi Controller.
 * @param params What to scan for, or NULL for every network.
 * @return 0, @c -ENETDOWN if stopped, @c -EBUSY while scanning, or another negative errno.
 */
int pbl_wifi_scan(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params);

/**
 * @brief Start joining a network, whose outcome reaches the connected callback.
 *
 * @param wifi Controller.
 * @param params Network to join.
 * @return 0, @c -ENETDOWN if stopped, or another negative errno.
 */
int pbl_wifi_connect(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_params *params);

/**
 * @brief Leave the network, or give up joining it.
 *
 * @param wifi Controller.
 * @param reason 802.11 reason code.
 * @return 0, @c -ENETDOWN if stopped, or another negative errno.
 */
int pbl_wifi_disconnect(const struct pbl_wifi *wifi, uint16_t reason);

/**
 * @brief Install a key of the connection.
 *
 * @param wifi Controller.
 * @param key Key.
 * @return 0, @c -ENETDOWN if stopped, or another negative errno.
 */
int pbl_wifi_add_key(const struct pbl_wifi *wifi, const struct pbl_wifi_key *key);

/**
 * @brief Open or close the port of the connection.
 *
 * A connection starts with its port closed, which only the frames of the key handshake pass.
 *
 * @param wifi Controller.
 * @param open Whether every frame passes.
 * @return 0, @c -ENETDOWN if stopped, or another negative errno.
 */
int pbl_wifi_set_port(const struct pbl_wifi *wifi, bool open);

/**
 * @brief Send an Ethernet frame, given in pieces.
 *
 * @param wifi Controller.
 * @param bufs Pieces, copied before the call returns.
 * @param num_bufs Number of pieces.
 * @return 0, @c -ENETDOWN if stopped, @c -EMSGSIZE for a frame too long or shorter than its
 *         header, @c -ENOBUFS without room, or another negative errno.
 */
int pbl_wifi_send(const struct pbl_wifi *wifi, const struct pbl_wifi_buf *bufs, size_t num_bufs);

/**
 * @brief Receive the next Ethernet frame.
 *
 * @param wifi Controller.
 * @param[out] buf Frame.
 * @param len Size of @p buf, in bytes.
 * @return Length of the frame, @c -EAGAIN without one, @c -EMSGSIZE if it did not fit and was
 *         dropped, or another negative errno.
 */
int pbl_wifi_recv(const struct pbl_wifi *wifi, void *buf, size_t len);

/**
 * @brief Let the radio sleep between beacons, or keep it on.
 *
 * @param wifi Controller.
 * @param enable Whether the radio sleeps.
 * @return 0, @c -ENOSYS if the controller cannot, or another negative errno.
 */
int pbl_wifi_set_power_save(const struct pbl_wifi *wifi, bool enable);

/**
 * @brief Set how often the radio of a station in power save wakes for its access point.
 *
 * By default it wakes for the beacons that announce broadcast traffic. With an interval it
 * wakes every that many beacons instead, and broadcast traffic sent in between is missed. The
 * interval is part of joining a network: it holds from the next connection on.
 *
 * @param wifi Controller.
 * @param beacons Beacons from one wake to the next, 0 for the default.
 * @return 0, @c -ENOSYS if the controller cannot, @c -EBUSY while connected, or another negative
 *         errno.
 */
int pbl_wifi_set_listen_interval(const struct pbl_wifi *wifi, uint16_t beacons);

/**
 * @brief Get the signal strength of the access point.
 *
 * @param wifi Controller.
 * @param[out] rssi_dbm Signal strength, in dBm.
 * @return 0, @c -ENOSYS if the controller cannot, or another negative errno.
 */
int pbl_wifi_get_rssi(const struct pbl_wifi *wifi, int8_t *rssi_dbm);

/**
 * @brief Report received frames waiting. For drivers.
 *
 * @param wifi Controller.
 */
void pbl_wifi_report_rx(const struct pbl_wifi *wifi);

/**
 * @brief Report a network found by the scan in progress. For drivers.
 *
 * @param wifi Controller.
 * @param bss Network.
 */
void pbl_wifi_report_scan_result(const struct pbl_wifi *wifi, const struct pbl_wifi_bss *bss);

/**
 * @brief Report the end of a scan. For drivers.
 *
 * @param wifi Controller.
 * @param status 0 or a negative errno.
 */
void pbl_wifi_report_scan_done(const struct pbl_wifi *wifi, int status);

/**
 * @brief Report the outcome of pbl_wifi_connect(). For drivers.
 *
 * @param wifi Controller.
 * @param status 0 or a negative errno.
 * @param bssid Address of the access point, with status 0.
 */
void pbl_wifi_report_connected(const struct pbl_wifi *wifi, int status,
                               const uint8_t bssid[PBL_WIFI_ADDR_LEN]);

/**
 * @brief Report the end of a connection. For drivers.
 *
 * @param wifi Controller.
 * @param reason 802.11 reason code.
 */
void pbl_wifi_report_disconnected(const struct pbl_wifi *wifi, uint16_t reason);

/** @} */
