/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/net/wifi.h>

/**
 * @file
 * @brief The WPA supplicant on a Wi-Fi controller.
 *
 * The supplicant picks the access point, asks the controller to join it, authenticates with
 * WPA3 networks and runs the key handshake. What owns the controller's callbacks passes its events
 * on with the pbl_wpa_report functions, and the frames of the handshake with pbl_wpa_input().
 */

/** EtherType of the frames of the handshake. */
#define PBL_WPA_ETHERTYPE 0x888eU

/** Security a network is joined with. */
enum pbl_wpa_auth {
  /** The best both sides offer: with a passphrase WPA3 or WPA2, else Enhanced Open or none. */
  PBL_WPA_AUTH_AUTO,
  /** WPA2 with a passphrase, or WPA with CCMP. */
  PBL_WPA_AUTH_WPA2,
  /** WPA3 with a passphrase. */
  PBL_WPA_AUTH_WPA3,
  /** Enhanced Open. */
  PBL_WPA_AUTH_OWE,
};

/** Why a network was not joined, or was left. */
enum pbl_wpa_failure {
  /** No access point of the network was found. */
  PBL_WPA_FAILURE_NOT_FOUND,
  /** The access point did not accept the passphrase. */
  PBL_WPA_FAILURE_AUTH,
  /** The access point refused to let the station in. */
  PBL_WPA_FAILURE_REJECTED,
  /** The connection was lost, or ended by the access point. */
  PBL_WPA_FAILURE_LOST,
};

/** A network to join. */
struct pbl_wpa_network {
  /** Network name. */
  const uint8_t *ssid;
  /** Its length, in bytes. */
  size_t ssid_len;
  /** Passphrase, or NULL for a network without one. */
  const char *passphrase;
  /** Security. */
  enum pbl_wpa_auth auth;
  /** Address of the access point, or NULL for any of the network. */
  const uint8_t *bssid;
  /** Channels it may be on, in MHz, or NULL for any. */
  const uint16_t *freqs_mhz;
  /** Number of channels. */
  size_t num_freqs;
  /** Whether the network hides its name, so that it is asked for by name. */
  bool hidden;
};

/** A scan. */
struct pbl_wpa_scan {
  /** Network name to ask for, or NULL for every network. */
  const uint8_t *ssid;
  /** Its length, in bytes. */
  size_t ssid_len;
  /** Channels to scan, in MHz, or NULL for every channel. */
  const uint16_t *freqs_mhz;
  /** Number of channels. */
  size_t num_freqs;
  /** Whether to only listen. */
  bool passive;
};

/** A joined network. */
struct pbl_wpa_link {
  /** Network name. */
  uint8_t ssid[PBL_WIFI_SSID_MAX];
  /** Its length, in bytes. */
  size_t ssid_len;
  /** Address of the access point. */
  uint8_t bssid[PBL_WIFI_ADDR_LEN];
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Security. */
  enum pbl_wifi_security security;
  /** Whether management frames are protected. */
  bool mfp;
  /** ISO 3166-1 code of the country the access point announces, or zeroes for none. */
  char country[2];
};

/** An access point to run. */
struct pbl_wpa_ap {
  /** Network name. */
  const uint8_t *ssid;
  /** Its length, in bytes. */
  size_t ssid_len;
  /** Passphrase, or NULL for a network without one. */
  const char *passphrase;
  /**
   * Security: with a passphrase, PBL_WPA_AUTH_AUTO takes WPA2 and WPA3 stations alike; without
   * one, it is an open network. PBL_WPA_AUTH_OWE is not offered.
   */
  enum pbl_wpa_auth auth;
  /** Channel center frequency, in MHz. */
  uint16_t freq_mhz;
  /** Whether the beacons leave the name out. */
  bool hidden;
  /** Most stations joined at a time. */
  unsigned int max_stations;
};

/** Events of the supplicant, called on its thread. */
struct pbl_wpa_callbacks {
  /** The network was joined and its keys are in place. */
  void (*joined)(const struct pbl_wpa_link *link, void *arg);
  /** The network was left. */
  void (*left)(void *arg);
  /**
   * A network was not joined, or was lost, with the 802.11 status or reason code where there is
   * one. The supplicant tries again.
   */
  void (*failed)(enum pbl_wpa_failure failure, uint16_t code, void *arg);
  /** The signal went below the threshold, or back above it. */
  void (*signal)(bool low, int8_t rssi_dbm, void *arg);
  /** A scan ended, could not be started or was given up on. */
  void (*scan_done)(void *arg);
  /** The access point started sending beacons, or stopped. */
  void (*ap)(bool up, void *arg);
  /**
   * The port of a station of the access point opened, as it joined with its keys in place, or
   * is closed, which it may already be.
   */
  void (*station)(const uint8_t addr[PBL_WIFI_ADDR_LEN], bool joined, void *arg);
};

/**
 * @brief Start the supplicant on a started controller.
 *
 * @param wifi Controller.
 * @param signal_dbm Signal below which it looks for a better access point, in dBm.
 * @param cb Events, which must outlive the supplicant.
 * @param arg Argument of the events.
 * @return 0 or a negative errno.
 */
int pbl_wpa_start(const struct pbl_wifi *wifi, int8_t signal_dbm,
                  const struct pbl_wpa_callbacks *cb, void *arg);

/**
 * @brief Stop the supplicant, before its controller.
 *
 * @return 0 or a negative errno.
 */
int pbl_wpa_stop(void);

/**
 * @brief Join one of the networks, and keep one joined.
 *
 * The first networks come first where several are found; the supplicant moves to a better
 * access point of the network joined when the signal is low.
 *
 * @param networks Networks, copied, or NULL with @p num 0 to join none.
 * @param num Number of networks.
 * @return 0, @c -EINVAL for a name or passphrase the security does not take, or another negative
 *         errno.
 */
int pbl_wpa_set_networks(const struct pbl_wpa_network *networks, size_t num);

/**
 * @brief Set the signal below which the supplicant looks for a better access point.
 *
 * @param dbm Threshold, in dBm.
 * @return 0 or a negative errno.
 */
int pbl_wpa_set_signal_threshold(int8_t dbm);

/**
 * @brief Leave the network and forget it.
 *
 * @return 0 or a negative errno.
 */
int pbl_wpa_disconnect(void);

/**
 * @brief Ask for a scan.
 *
 * @param scan Scan, copied.
 * @return 0 or a negative errno.
 */
int pbl_wpa_scan(const struct pbl_wpa_scan *scan);

/**
 * @brief Run an access point instead of joining networks.
 *
 * @param ap Access point, copied.
 * @return 0, @c -EINVAL for a name or passphrase the security does not take, @c -ENOSYS if the
 *         controller cannot, or another negative errno.
 */
int pbl_wpa_start_ap(const struct pbl_wpa_ap *ap);

/**
 * @brief Stop the access point, with its stations dropped.
 *
 * @return 0, @c -EALREADY if none runs, or another negative errno.
 */
int pbl_wpa_stop_ap(void);

/** A network was found by the scan in progress. */
void pbl_wpa_report_scan_result(const struct pbl_wifi_bss *bss);

/** The scan ended. */
void pbl_wpa_report_scan_done(int status);

/** The access point has to be authenticated with. */
void pbl_wpa_report_auth_required(const uint8_t bssid[PBL_WIFI_ADDR_LEN]);

/** The signal crossed the threshold. */
void pbl_wpa_report_signal(bool low, int8_t rssi_dbm);

/** A management frame was received. */
void pbl_wpa_report_mgmt(const uint8_t *frame, size_t len);

/** The controller joined the access point, or failed to. */
void pbl_wpa_report_connected(const struct pbl_wifi_connect_result *result);

/** A management frame given to the controller was sent. */
void pbl_wpa_report_mgmt_sent(const uint8_t *frame, size_t len, bool ack);

/** The controller left the access point. */
void pbl_wpa_report_disconnected(uint16_t reason);

/**
 * @brief Give the supplicant a received frame of the handshake.
 *
 * @param src Address it came from.
 * @param data What follows its Ethernet header.
 * @param len Length of that, in bytes.
 */
void pbl_wpa_input(const uint8_t src[PBL_WIFI_ADDR_LEN], const void *data, size_t len);
