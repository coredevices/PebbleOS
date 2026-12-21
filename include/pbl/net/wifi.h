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
 * joins the network asked for, an open or a WPA2 one, and joins it again when the connection is
 * lost. The interface has its link up while a network is joined and its keys are in place: its
 * addresses then come as on any other interface, and its events from pbl_net_subscribe().
 *
 * @code{.c}
 * pbl_net_wifi_start();
 * pbl_net_wifi_connect("network", "passphrase");
 * @endcode
 */

/** Longest network name, in bytes. */
#define PBL_NET_WIFI_SSID_MAX 32U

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
  /** Whether the network asks for a passphrase. */
  bool secure;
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
 * @param cb Called for each network found, on another thread, and with NULL at the end.
 * @param arg Argument of @p cb.
 * @retval 0 Success: the scan runs.
 * @retval -ENETDOWN Not started.
 * @retval -EBUSY A scan asked for here is running.
 */
int pbl_net_wifi_scan(pbl_net_wifi_scan_cb cb, void *arg);

/**
 * @brief Join a network, and keep it joined until pbl_net_wifi_disconnect().
 *
 * Returns once the network is set: the link of the interface tells when it is joined.
 *
 * @param ssid Network name.
 * @param passphrase Passphrase of 8 to 63 characters, or NULL for an open network.
 * @retval 0 Success.
 * @retval -EINVAL Invalid name or passphrase.
 * @retval -ENETDOWN Not started.
 */
int pbl_net_wifi_connect(const char *ssid, const char *passphrase);

/**
 * @brief Leave the network and forget it.
 *
 * @retval 0 Success.
 * @retval -ENETDOWN Not started.
 */
int pbl_net_wifi_disconnect(void);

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
