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
 * The supplicant picks the access point, asks the controller to join it and runs the key
 * handshake. What owns the controller's callbacks passes its events on with the pbl_wpa_report
 * functions, and the frames of the handshake with pbl_wpa_input().
 */

/** EtherType of the frames of the handshake. */
#define PBL_WPA_ETHERTYPE 0x888eU

/** Events of the supplicant, called on its thread. */
struct pbl_wpa_callbacks {
  /** The network was joined and its keys are in place, or it was left. */
  void (*link)(bool up, void *arg);
  /** A scan ended, could not be started or was given up on. */
  void (*scan_done)(void *arg);
};

/**
 * @brief Start the supplicant on a started controller.
 *
 * @param wifi Controller.
 * @param cb Events, which must outlive the supplicant.
 * @param arg Argument of the events.
 * @return 0 or a negative errno.
 */
int pbl_wpa_start(const struct pbl_wifi *wifi, const struct pbl_wpa_callbacks *cb, void *arg);

/**
 * @brief Stop the supplicant, before its controller.
 *
 * @return 0 or a negative errno.
 */
int pbl_wpa_stop(void);

/**
 * @brief Join a network, and keep it joined.
 *
 * @param ssid Network name.
 * @param ssid_len Its length, in bytes.
 * @param passphrase Passphrase of a WPA2 network, or NULL for an open one.
 * @return 0 or a negative errno.
 */
int pbl_wpa_connect(const uint8_t *ssid, size_t ssid_len, const char *passphrase);

/**
 * @brief Leave the network and forget it.
 *
 * @return 0 or a negative errno.
 */
int pbl_wpa_disconnect(void);

/**
 * @brief Ask for a scan of every network.
 *
 * @return 0 or a negative errno.
 */
int pbl_wpa_scan(void);

/** A network was found by the scan in progress. */
void pbl_wpa_report_scan_result(const struct pbl_wifi_bss *bss);

/** The scan ended. */
void pbl_wpa_report_scan_done(int status);

/** The controller joined the access point, or failed to. */
void pbl_wpa_report_connected(int status, const uint8_t bssid[PBL_WIFI_ADDR_LEN]);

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
