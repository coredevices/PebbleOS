/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @file
 * @brief Wi-Fi station of the network stack.
 *
 * The board's Wi-Fi controller as the interface wlan0 of the stack. Once started it scans and
 * joins the network asked for, open, Enhanced Open, WPA2 or WPA3, and joins it again when the
 * connection is lost. The interface has its link up while a network is joined and its keys are in
 * place: its addresses then come as on any other interface, and its events from
 * pbl_net_subscribe(), where PBL_NET_EVENT_WIFI tells that pbl_net_wifi_get_status() changed.
 *
 * @code{.c}
 * pbl_net_wifi_start();
 * pbl_net_wifi_connect(&(struct pbl_net_wifi_params){
 *   .ssid = "network",
 *   .passphrase = "passphrase",
 * });
 * @endcode
 */

/** Longest network name, in bytes. */
#define PBL_NET_WIFI_SSID_MAX 32U

/** Security of a network. */
enum pbl_net_wifi_security {
  /** None. */
  PBL_NET_WIFI_SECURITY_OPEN,
  /** Encrypted without a passphrase, known as Enhanced Open. */
  PBL_NET_WIFI_SECURITY_OWE,
  /** WEP, which cannot be joined. */
  PBL_NET_WIFI_SECURITY_WEP,
  /** WPA with a passphrase. */
  PBL_NET_WIFI_SECURITY_WPA_PSK,
  /** WPA2 with a passphrase. */
  PBL_NET_WIFI_SECURITY_WPA2_PSK,
  /** WPA2 or WPA3 with a passphrase, as each station can. */
  PBL_NET_WIFI_SECURITY_WPA2_WPA3,
  /** WPA3 with a passphrase. */
  PBL_NET_WIFI_SECURITY_WPA3_SAE,
  /** With an authentication server, which cannot be joined. */
  PBL_NET_WIFI_SECURITY_ENTERPRISE,
  /** Another one. */
  PBL_NET_WIFI_SECURITY_UNKNOWN,
};

/** Security a network is joined with. */
enum pbl_net_wifi_auth {
  /**
   * The best both sides offer: with a passphrase WPA3, else WPA2; without one Enhanced Open,
   * else none.
   */
  PBL_NET_WIFI_AUTH_AUTO,
  /** WPA2 only, with a passphrase of 8 to 63 characters. */
  PBL_NET_WIFI_AUTH_WPA2,
  /** WPA3 only, with a passphrase of any length, and protected management frames. */
  PBL_NET_WIFI_AUTH_WPA3,
  /** Enhanced Open only, without a passphrase. */
  PBL_NET_WIFI_AUTH_OWE,
};

/** Frequency band. */
enum pbl_net_wifi_band {
  /** Any. */
  PBL_NET_WIFI_BAND_ANY,
  /** 2.4 GHz. */
  PBL_NET_WIFI_BAND_2G4,
  /** 5 GHz. */
  PBL_NET_WIFI_BAND_5G,
};

/** A network to join. */
struct pbl_net_wifi_params {
  /** Network name. */
  const char *ssid;
  /** Passphrase, or NULL for a network without one. */
  const char *passphrase;
  /** Security. */
  enum pbl_net_wifi_auth auth;
  /** Address of the access point to join, or NULL for any of the network. */
  const uint8_t *bssid;
  /** Band the access point has to be on. */
  enum pbl_net_wifi_band band;
  /** Channel center frequency, in MHz, of the access point, or 0 for any. */
  uint16_t freq_mhz;
  /** Whether the network hides its name, so that it is asked for by name. */
  bool hidden;
};

/** Options of a scan. */
struct pbl_net_wifi_scan_params {
  /** Network name to ask for, which finds a hidden one, or NULL for every network. */
  const char *ssid;
  /** Band to scan. */
  enum pbl_net_wifi_band band;
  /** Channel center frequency to scan, in MHz, or 0 for every one of the band. */
  uint16_t freq_mhz;
  /** Whether to only listen for networks, without asking. */
  bool passive;
};

/** An access point to run. */
struct pbl_net_wifi_ap_params {
  /** Network name. */
  const char *ssid;
  /** Passphrase, or NULL for a network without one. */
  const char *passphrase;
  /**
   * Security: PBL_NET_WIFI_AUTH_AUTO takes WPA2 and WPA3 stations alike with a passphrase, and
   * makes an open network without one. Enhanced Open is not offered.
   */
  enum pbl_net_wifi_auth auth;
  /** Channel center frequency, in MHz, or 0 for one the country allows. */
  uint16_t freq_mhz;
  /** Whether the beacons leave the name out. */
  bool hidden;
};

/** State of the station. */
enum pbl_net_wifi_state {
  /** Not started. */
  PBL_NET_WIFI_STATE_STOPPED,
  /** Started, without a network to join. */
  PBL_NET_WIFI_STATE_IDLE,
  /** Joining the network. */
  PBL_NET_WIFI_STATE_CONNECTING,
  /** Joined, with its keys in place. */
  PBL_NET_WIFI_STATE_CONNECTED,
  /** Running an access point, whose name, address, channel and security the status holds. */
  PBL_NET_WIFI_STATE_AP,
};

/** Why the network was not joined, or was left. */
enum pbl_net_wifi_failure {
  /** None since the network was asked for. */
  PBL_NET_WIFI_FAILURE_NONE,
  /** No access point of the network was found. */
  PBL_NET_WIFI_FAILURE_NOT_FOUND,
  /** The access point did not accept the passphrase. */
  PBL_NET_WIFI_FAILURE_AUTH,
  /** The access point refused to let the station in. */
  PBL_NET_WIFI_FAILURE_REJECTED,
  /** The connection was lost, or ended by the access point. */
  PBL_NET_WIFI_FAILURE_LOST,
};

/** State of the station and its network. */
struct pbl_net_wifi_status {
  /** State. */
  enum pbl_net_wifi_state state;
  /** The last failure, which the station goes on trying after. */
  enum pbl_net_wifi_failure failure;
  /** 802.11 status or reason code of the failure, 0 if none came. */
  uint16_t failure_code;
  /** Name of the network joined or asked for, which is not a string. The rest is only valid
   *  connected. */
  uint8_t ssid[PBL_NET_WIFI_SSID_MAX];
  /** Length of the network name, in bytes. */
  size_t ssid_len;
  /** Address of the access point. */
  uint8_t bssid[6];
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Security the network was joined with. */
  enum pbl_net_wifi_security security;
  /** Whether management frames are protected. */
  bool mfp;
  /** Signal strength, in dBm, or 0 if unknown. */
  int8_t rssi_dbm;
  /** Rate frames are sent at, in kbit/s, or 0 if unknown. */
  uint32_t tx_rate_kbps;
  /** Whether the signal is below the threshold, see pbl_net_wifi_set_signal_threshold(). */
  bool signal_low;
};

/** A saved network, as listed. */
struct pbl_net_wifi_network {
  /** Network name, as a string. */
  char ssid[PBL_NET_WIFI_SSID_MAX + 1];
  /** Security. */
  enum pbl_net_wifi_auth auth;
  /** Whether it has a passphrase. */
  bool has_passphrase;
};

/** A network found by a scan. */
struct pbl_net_wifi_scan_result {
  /** Network name, which is not a string: empty for a hidden network. */
  uint8_t ssid[PBL_NET_WIFI_SSID_MAX];
  /** Length of the network name, in bytes. */
  size_t ssid_len;
  /** Address of the access point. */
  uint8_t bssid[6];
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Signal strength, in dBm. */
  int8_t rssi_dbm;
  /** Security. */
  enum pbl_net_wifi_security security;
};

/**
 * @brief Called for each network a scan finds, and at its end.
 *
 * The end comes once for each scan, also for one that fails or that pbl_net_wifi_stop() cuts short.
 * It must not call the functions of this file.
 *
 * @param result Network, valid during the call, or NULL when the scan has ended.
 * @param arg Argument given to pbl_net_wifi_scan().
 */
typedef void (*pbl_net_wifi_scan_cb)(const struct pbl_net_wifi_scan_result *result, void *arg);

/**
 * @brief Power the Wi-Fi controller and start the station.
 *
 * @retval 0 Success.
 * @retval -ENETDOWN The stack is not started.
 * @retval -ENODEV No Wi-Fi controller, or no interface left for it.
 * @retval -EALREADY Already started.
 * @return Another negative errno from the controller.
 */
int pbl_net_wifi_start(void);

/**
 * @brief Leave the network and power the Wi-Fi controller off.
 *
 * @retval 0 Success.
 * @retval -EALREADY Not started.
 */
int pbl_net_wifi_stop(void);

/**
 * @brief Scan for networks.
 *
 * @param params Options, or NULL to ask every channel for every network.
 * @param cb Called for each network found, on another thread, and with NULL at the end.
 * @param arg Argument of @p cb.
 * @retval 0 Success: the scan runs.
 * @retval -ENETDOWN Not started.
 * @retval -EBUSY A scan asked for here is running.
 * @retval -EINVAL Invalid name, or a channel the country does not allow.
 */
int pbl_net_wifi_scan(const struct pbl_net_wifi_scan_params *params, pbl_net_wifi_scan_cb cb,
                      void *arg);

/**
 * @brief Join a network, and keep it joined until pbl_net_wifi_disconnect().
 *
 * Returns once the network is set: the link of the interface tells when it is joined, and
 * pbl_net_wifi_get_status() why it is not. Among the access points of the network, the station
 * moves to a better one when the signal goes below the threshold.
 *
 * @param params Network, copied, or NULL for whichever saved network is found, the first saved
 *               first.
 * @retval 0 Success.
 * @retval -EINVAL Invalid name, passphrase or channel, or a passphrase the security does not take.
 * @retval -ENETDOWN Not started.
 */
int pbl_net_wifi_connect(const struct pbl_net_wifi_params *params);

/**
 * @brief Save a network, which the station joins when started, if it finds no earlier one.
 *
 * A saved network of the same name is replaced, and keeps its place. With @c CONFIG_NET_WIFI_STORE
 * the networks are kept in a settings file, read at the first start.
 *
 * @param params Network.
 * @retval 0 Success.
 * @retval -EINVAL Invalid name, passphrase or channel.
 * @retval -ENOMEM As many networks as @c CONFIG_NET_WIFI_NETWORKS are saved.
 * @return Another negative errno if the settings file could not be written.
 */
int pbl_net_wifi_add_network(const struct pbl_net_wifi_params *params);

/**
 * @brief Forget a saved network.
 *
 * @param ssid Network name.
 * @retval 0 Success.
 * @retval -ENOENT No such network is saved.
 * @return Another negative errno if the settings file could not be written.
 */
int pbl_net_wifi_remove_network(const char *ssid);

/**
 * @brief List the saved networks, the first one first.
 *
 * @param[out] networks Networks.
 * @param max Room in @p networks.
 * @return Number of networks saved, which may be more than @p max.
 */
size_t pbl_net_wifi_get_networks(struct pbl_net_wifi_network *networks, size_t max);

/**
 * @brief Set the signal below which the station looks for a better access point, and tells.
 *
 * The signal crossing it is told by a @c PBL_NET_EVENT_WIFI event, and the @c signal_low field of
 * the status. It defaults to @c CONFIG_NET_WIFI_SIGNAL_THRESHOLD and is kept across stops.
 *
 * @param dbm Threshold, in dBm, below 0.
 * @retval 0 Success.
 * @retval -EINVAL Not below 0.
 */
int pbl_net_wifi_set_signal_threshold(int8_t dbm);

/**
 * @brief Leave the network and forget it.
 *
 * @retval 0 Success.
 * @retval -ENETDOWN Not started.
 */
int pbl_net_wifi_disconnect(void);

/**
 * @brief Run an access point instead of joining networks.
 *
 * The network joined, if any, is left; joining one stops the access point. Stations that join
 * are told with @c PBL_NET_EVENT_WIFI. The interface keeps its addresses: an address is set on
 * it for the stations to reach it.
 *
 * @param params Access point.
 * @retval 0 Success.
 * @retval -EINVAL A name, passphrase or channel that cannot be used.
 * @retval -ENETDOWN Not started.
 * @retval -EALREADY One is running.
 * @retval -ENOSYS The controller cannot.
 */
int pbl_net_wifi_ap_start(const struct pbl_net_wifi_ap_params *params);

/**
 * @brief Stop the access point, with its stations dropped.
 *
 * @retval 0 Success.
 * @retval -EALREADY None is running.
 */
int pbl_net_wifi_ap_stop(void);

/**
 * @brief Get the stations joined to the access point.
 *
 * @param[out] addrs Addresses.
 * @param max Room in @p addrs.
 * @return Number of stations, which may be above @p max.
 */
size_t pbl_net_wifi_ap_get_stations(uint8_t (*addrs)[6], size_t max);

/**
 * @brief Get the state of the station.
 *
 * @param[out] status State.
 * @retval 0 Success.
 */
int pbl_net_wifi_get_status(struct pbl_net_wifi_status *status);

/**
 * @brief Set the country the station is in, whose rules on channels and power it follows.
 *
 * Without one set, the station follows the country its access point announces until it is told to
 * leave the network or no longer finds it, and @c CONFIG_WIFI_COUNTRY otherwise. A country set is
 * kept across stops.
 *
 * @param country ISO 3166-1 code of two upper case letters, "00" for the rules that hold nearly
 *                anywhere, or NULL to go back to following the access point.
 * @retval 0 Success.
 * @retval -EINVAL A country without rules.
 * @retval -ENODEV No Wi-Fi controller.
 * @retval -EBUSY Started, with a controller that cannot change it then.
 */
int pbl_net_wifi_set_country(const char *country);

/**
 * @brief Get the country the station is in.
 *
 * @param[out] country Code of the country, as a string.
 * @retval 0 Success.
 * @retval -ENODEV No Wi-Fi controller.
 */
int pbl_net_wifi_get_country(char country[3]);

/**
 * @brief Choose the MAC address of the station, from its next start on.
 *
 * @param mac Address, or NULL for the controller's own.
 * @retval 0 Success.
 * @retval -EINVAL A group address, or an empty one.
 * @retval -EBUSY Started.
 * @retval -ENODEV No Wi-Fi controller.
 * @retval -ENOSYS The controller cannot.
 */
int pbl_net_wifi_set_mac(const uint8_t *mac);

/**
 * @brief Let the radio sleep between the beacons of the network, or keep it on.
 *
 * Asleep, the station hears of what the access point holds for it at the next beacon, which
 * delays what it receives. The choice is kept across stops; the radio is kept on by default.
 *
 * @param enable Whether the radio sleeps.
 * @retval 0 Success.
 * @retval -ENOSYS The controller cannot.
 */
int pbl_net_wifi_set_power_save(bool enable);

/**
 * @brief Set how often the radio of the station wakes for its access point in power save.
 *
 * By default it wakes for the beacons that announce broadcast traffic. With an interval it
 * wakes every that many beacons instead, and broadcast traffic sent in between is missed. The
 * interval holds from the next network joined on, and is kept across stops.
 *
 * @param beacons Beacons from one wake to the next, 0 for the default.
 * @retval 0 Success.
 * @retval -ENOSYS The controller cannot.
 * @retval -EBUSY A network is joined.
 */
int pbl_net_wifi_set_listen_interval(uint16_t beacons);
