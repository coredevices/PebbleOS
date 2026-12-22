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
 * holds no secret: the frames of the key handshake reach the user next to the others, told apart
 * by their EtherType, and the user installs the keys it derives and then opens the port. WPA3
 * networks also authenticate with their passphrase before that, with management frames the user
 * exchanges.
 *
 * A controller may also be an access point. It sends the beacons the user makes and leaves the
 * stations to the user: their management frames reach the user, which answers them, adds the
 * stations it accepts, runs their key handshakes and opens their ports.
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

/** @brief Security of a network. */
enum pbl_wifi_security {
  /** None. */
  PBL_WIFI_SECURITY_OPEN,
  /** Encrypted without a passphrase, known as Enhanced Open. */
  PBL_WIFI_SECURITY_OWE,
  /** WEP, which protects nothing. */
  PBL_WIFI_SECURITY_WEP,
  /** WPA with a passphrase. */
  PBL_WIFI_SECURITY_WPA_PSK,
  /** WPA2 with a passphrase. */
  PBL_WIFI_SECURITY_WPA2_PSK,
  /** WPA2 or WPA3 with a passphrase, as each station can. */
  PBL_WIFI_SECURITY_WPA2_WPA3,
  /** WPA3 with a passphrase. */
  PBL_WIFI_SECURITY_WPA3_SAE,
  /** WPA, WPA2 or WPA3 with an authentication server. */
  PBL_WIFI_SECURITY_ENTERPRISE,
  /** Another one. */
  PBL_WIFI_SECURITY_UNKNOWN,
};

/** @brief A channel that may be used. */
struct pbl_wifi_chan {
  /** Center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Highest transmit power, in dBm. */
  uint8_t power_dbm;
  /** Whether nothing is sent on it before an access point was heard there. */
  bool passive;
};

/** @brief Most channels a country allows. */
#define PBL_WIFI_CHANS_MAX 38U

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
  /** Center frequencies of the channels to scan, in MHz, or NULL for every channel. */
  const uint16_t *freqs_mhz;
  /** Number of channels to scan. */
  size_t num_freqs;
  /** Whether to only listen, on every channel, instead of asking for networks. */
  bool passive;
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
  /** Whether management frames have to be protected. */
  bool mfp;
  /** Information elements of the association request: the RSN element, or NULL. */
  const uint8_t *ies;
  /** Length of the information elements, in bytes. */
  size_t ies_len;
};

/** @brief The outcome of joining a network. */
struct pbl_wifi_connect_result {
  /** 802.11 status code, 0 for success: the rest is only valid then. */
  uint16_t status;
  /** Address of the access point. */
  uint8_t bssid[PBL_WIFI_ADDR_LEN];
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Information elements of the association request, valid during the call. */
  const uint8_t *req_ies;
  /** Length of the information elements of the request, in bytes. */
  size_t req_ies_len;
  /** Information elements of the association response, valid during the call. */
  const uint8_t *resp_ies;
  /** Length of the information elements of the response, in bytes. */
  size_t resp_ies_len;
};

/** @brief State of the connection. */
struct pbl_wifi_link {
  /** Signal strength of the access point, in dBm. */
  int8_t rssi_dbm;
  /** Rate frames are sent at, in kbit/s, or 0 if unknown. */
  uint32_t tx_rate_kbps;
};

/** @brief A key. */
struct pbl_wifi_key {
  /** Cipher. */
  enum pbl_wifi_cipher cipher;
  /** Key index. */
  uint8_t idx;
  /** Whether it is a pairwise key instead of a group key. */
  bool pairwise;
  /** Station a pairwise key of an access point is for, NULL for the access point joined. */
  const uint8_t *addr;
  /** Key. */
  const uint8_t *key;
  /** Length of the key, in bytes. */
  size_t key_len;
  /** Receive sequence counter the key starts from, least significant byte first, or NULL. */
  const uint8_t *seq;
};

/** @brief An access point to start. */
struct pbl_wifi_ap_params {
  /** Network name. */
  const uint8_t *ssid;
  /** Length of the network name, in bytes. */
  size_t ssid_len;
  /** Whether the beacons leave the name out. */
  bool hidden;
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Time between beacons, in time units of 1024 us. */
  uint16_t beacon_interval;
  /** Beacons between the ones that tell of buffered group frames. */
  uint8_t dtim_period;
  /** Beacon, from its 802.11 header up to the traffic indication map. */
  const uint8_t *head;
  /** Length of the beacon head, in bytes. */
  size_t head_len;
  /** Information elements of the beacon after the traffic indication map. */
  const uint8_t *tail;
  /** Length of the beacon tail, in bytes. */
  size_t tail_len;
  /** Pairwise cipher of the stations, PBL_WIFI_CIPHER_NONE for an open network. */
  enum pbl_wifi_cipher pairwise;
  /** Group cipher. */
  enum pbl_wifi_cipher group;
};

/** @brief A station an access point accepted. */
struct pbl_wifi_station_params {
  /** Address. */
  const uint8_t *addr;
  /** Association identifier. */
  uint16_t aid;
  /** Capability information field of its association request. */
  uint16_t capability;
  /** Beacons between its wakeups. */
  uint16_t listen_interval;
  /** Supported rates, in units of 500 kbit/s, with the basic rate bit. */
  const uint8_t *rates;
  /** Number of supported rates. */
  size_t num_rates;
  /** Its HT capabilities element, without the header, or NULL. */
  const uint8_t *ht_caps;
  /** Whether its management frames are protected. */
  bool mfp;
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
   * The access point has to be authenticated with, for a connection asked for with
   * PBL_WIFI_AUTH_SAE: the user exchanges the authentication frames, with pbl_wifi_send_mgmt()
   * and the mgmt callback, and ends with pbl_wifi_auth_done().
   */
  void (*auth_required)(const struct pbl_wifi *wifi, const uint8_t bssid[PBL_WIFI_ADDR_LEN],
                        void *arg);
  /** A management frame the controller leaves to its user was received, from its 802.11 header. */
  void (*mgmt)(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len, void *arg);
  /** The signal of the access point went below the threshold, or back above it. */
  void (*signal)(const struct pbl_wifi *wifi, bool low, int8_t rssi_dbm, void *arg);
  /** The connection asked for was made, with its port still closed, or was not. */
  void (*connected)(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_result *result,
                    void *arg);
  /** The connection ended, with the 802.11 reason code. */
  void (*disconnected)(const struct pbl_wifi *wifi, uint16_t reason, void *arg);
  /** A management frame given to pbl_wifi_send_mgmt() was sent, acknowledged or not. */
  void (*mgmt_sent)(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len, bool ack,
                    void *arg);
};

/**
 * @brief Driver operations. Required unless noted.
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
  /** Optional. Use another address than its own from the next start on, or its own with NULL. */
  int (*set_addr)(const struct pbl_wifi *wifi, const uint8_t *addr);
  /** Optional. Take the channels of pbl_wifi_get_channels() again, on a started controller. */
  int (*update_channels)(const struct pbl_wifi *wifi);
  /** Start a scan. */
  int (*scan)(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params);
  /** Start joining a network. */
  int (*connect)(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_params *params);
  /** Leave the network, with an 802.11 reason code. */
  int (*disconnect)(const struct pbl_wifi *wifi, uint16_t reason);
  /** Optional. Send a management frame, given from its 802.11 header. */
  int (*send_mgmt)(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len);
  /** Optional, with send_mgmt. Go on joining after the authentication, by its 802.11 status. */
  int (*auth_done)(const struct pbl_wifi *wifi, uint16_t status);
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
  /** Optional. Report the signal crossing a threshold, in dBm, or 0 for none. */
  int (*set_signal_threshold)(const struct pbl_wifi *wifi, int8_t dbm, uint8_t hysteresis_db);
  /** Optional. Get the state of the connection. */
  int (*get_link)(const struct pbl_wifi *wifi, struct pbl_wifi_link *link);
  /**
   * Optional, with send_mgmt. Become an access point sending the beacon given, or send a new
   * one. Management frames from stations then go to the mgmt callback.
   */
  int (*start_ap)(const struct pbl_wifi *wifi, const struct pbl_wifi_ap_params *params);
  /** Optional, with start_ap. Stop being an access point. */
  int (*stop_ap)(const struct pbl_wifi *wifi);
  /** Optional, with start_ap. Add a station the access point accepted, with its port closed. */
  int (*add_station)(const struct pbl_wifi *wifi, const struct pbl_wifi_station_params *params);
  /** Optional, with start_ap. Remove a station. */
  int (*remove_station)(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN]);
  /** Optional, with start_ap. Open or close the port of a station. */
  int (*set_station_port)(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN],
                          bool open);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_wifi_state {
  struct pbl_mutex lock;
  const struct pbl_wifi_callbacks *cb;
  void *arg;
  char country[2];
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
 * @brief Choose the MAC address of a stopped controller, from its next start on.
 *
 * @param wifi Controller.
 * @param addr Address, or NULL for the controller's own.
 * @return 0, @c -EINVAL for a group address or an empty one, @c -EBUSY if the controller is
 *         started, @c -ENOSYS if it cannot, or another negative errno.
 */
int pbl_wifi_set_addr(const struct pbl_wifi *wifi, const uint8_t *addr);

/**
 * @brief Set the country the controller is in, whose rules it follows.
 *
 * It decides the channels and the transmit power. The default is @c CONFIG_WIFI_COUNTRY, and the
 * country is kept across stops.
 *
 * @param wifi Controller.
 * @param country ISO 3166-1 code of two upper case letters, or "00" for the rules that hold
 *                nearly anywhere, which only listen on most 5 GHz channels.
 * @return 0, @c -EINVAL for a country without rules, @c -EBUSY if the controller is started and
 *         cannot change it then, or another negative errno.
 */
int pbl_wifi_set_country(const struct pbl_wifi *wifi, const char *country);

/**
 * @brief Get the country the controller is in.
 *
 * @param wifi Controller.
 * @param[out] country Code of the country, as a string.
 */
void pbl_wifi_get_country(const struct pbl_wifi *wifi, char country[3]);

/**
 * @brief Get the channels the country of the controller allows.
 *
 * @param wifi Controller.
 * @param[out] chans Channels, by rising frequency.
 * @return Number of channels.
 */
size_t pbl_wifi_get_channels(const struct pbl_wifi *wifi,
                             struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX]);

/**
 * @brief Find an information element.
 *
 * @param ies Information elements.
 * @param ies_len Length of the information elements, in bytes.
 * @param id Element identifier.
 * @param[out] len Length of the element found, in bytes.
 * @return Contents of the first element with the identifier, or NULL without one.
 */
const uint8_t *pbl_wifi_find_ie(const uint8_t *ies, size_t ies_len, uint8_t id, size_t *len);

/**
 * @brief Tell the security of a network found by a scan.
 *
 * @param bss Network.
 * @return Security.
 */
enum pbl_wifi_security pbl_wifi_get_security(const struct pbl_wifi_bss *bss);

/**
 * @brief Start a scan, whose networks and end reach the callbacks.
 *
 * @param wifi Controller.
 * @param params What to scan for, or NULL for every network.
 * @return 0, @c -ENETDOWN if stopped, @c -EBUSY while scanning, @c -EINVAL if none of the
 *         channels is allowed, or another negative errno.
 */
int pbl_wifi_scan(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params);

/**
 * @brief Start joining a network, whose outcome reaches the connected callback.
 *
 * Joined to another access point of the same network, the controller moves to the new one.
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
 * @brief Send a management frame, as the authentication asks for.
 *
 * @param wifi Controller.
 * @param frame Frame, from its 802.11 header, copied before the call returns.
 * @param len Length of the frame, in bytes.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, @c -EMSGSIZE for a
 *         frame too long, or another negative errno.
 */
int pbl_wifi_send_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len);

/**
 * @brief End the authentication the auth_required callback asked for.
 *
 * The controller goes on joining, or gives up.
 *
 * @param wifi Controller.
 * @param status 802.11 status code, 0 for success.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_auth_done(const struct pbl_wifi *wifi, uint16_t status);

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
 * @brief Report the signal of the access point crossing a threshold, to the signal callback.
 *
 * It holds for the connections that follow too, until stopped.
 *
 * @param wifi Controller.
 * @param dbm Threshold, in dBm, or 0 for none.
 * @param hysteresis_db How far the signal goes past the threshold before it is reported, in dB.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_set_signal_threshold(const struct pbl_wifi *wifi, int8_t dbm, uint8_t hysteresis_db);

/**
 * @brief Get the state of the connection.
 *
 * @param wifi Controller.
 * @param[out] link State.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOTCONN without a connection, @c -ENOSYS if the
 *         controller cannot, or another negative errno.
 */
int pbl_wifi_get_link(const struct pbl_wifi *wifi, struct pbl_wifi_link *link);

/**
 * @brief Become an access point sending the beacon given, or send a new one.
 *
 * Management frames from stations then reach the mgmt callback, for the user to answer with
 * pbl_wifi_send_mgmt().
 *
 * @param wifi Controller.
 * @param params Access point.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_start_ap(const struct pbl_wifi *wifi, const struct pbl_wifi_ap_params *params);

/**
 * @brief Stop being an access point, with its stations dropped.
 *
 * @param wifi Controller.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_stop_ap(const struct pbl_wifi *wifi);

/**
 * @brief Add a station the access point accepted, with its port closed.
 *
 * @param wifi Controller.
 * @param params Station.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_add_station(const struct pbl_wifi *wifi, const struct pbl_wifi_station_params *params);

/**
 * @brief Remove a station of the access point, with its keys.
 *
 * @param wifi Controller.
 * @param addr Address of the station.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_remove_station(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN]);

/**
 * @brief Open or close the port of a station of the access point.
 *
 * @param wifi Controller.
 * @param addr Address of the station.
 * @param open Whether every frame passes, not only those of the key handshake.
 * @return 0, @c -ENETDOWN if stopped, @c -ENOSYS if the controller cannot, or another negative
 *         errno.
 */
int pbl_wifi_set_station_port(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN],
                              bool open);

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
 * @brief Report that the access point has to be authenticated with. For drivers.
 *
 * @param wifi Controller.
 * @param bssid Address of the access point.
 */
void pbl_wifi_report_auth_required(const struct pbl_wifi *wifi,
                                   const uint8_t bssid[PBL_WIFI_ADDR_LEN]);

/**
 * @brief Report a received management frame. For drivers.
 *
 * @param wifi Controller.
 * @param frame Frame, from its 802.11 header.
 * @param len Length of the frame, in bytes.
 */
void pbl_wifi_report_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len);

/**
 * @brief Report the signal crossing the threshold. For drivers.
 *
 * @param wifi Controller.
 * @param low Whether it went below.
 * @param rssi_dbm Signal strength, in dBm.
 */
void pbl_wifi_report_signal(const struct pbl_wifi *wifi, bool low, int8_t rssi_dbm);

/**
 * @brief Report the outcome of pbl_wifi_connect(). For drivers.
 *
 * @param wifi Controller.
 * @param result Outcome.
 */
void pbl_wifi_report_connected(const struct pbl_wifi *wifi,
                               const struct pbl_wifi_connect_result *result);

/**
 * @brief Report a management frame given to pbl_wifi_send_mgmt() as sent. For drivers.
 *
 * @param wifi Controller.
 * @param frame Frame, from its 802.11 header.
 * @param len Length of the frame, in bytes.
 * @param ack Whether the peer acknowledged it.
 */
void pbl_wifi_report_mgmt_sent(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len,
                               bool ack);

/**
 * @brief Report the end of a connection. For drivers.
 *
 * @param wifi Controller.
 * @param reason 802.11 reason code.
 */
void pbl_wifi_report_disconnected(const struct pbl_wifi *wifi, uint16_t reason);

/** @} */
