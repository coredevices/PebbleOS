/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Host end of the nl80211 Wi-Fi controller: the Linux wireless interface named with -w, driven
// over nl80211 with the 802.11 state machine in user space, and its frames over a packet socket.
// A thread of its own queues what the kernel tells, for the firmware.

#define WIFI_NL_ADDR_LEN  6
#define WIFI_NL_FRAME_MAX 2346

#define WIFI_NL_NONE    (-1)
#define WIFI_NL_TOO_BIG (-2)

enum wifi_nl_event_type {
  //! A network found by the scan: addr, freq, signal, capability, IEs in data.
  WIFI_NL_EV_BSS,
  //! The scan ended, status 0, or was aborted.
  WIFI_NL_EV_SCAN_DONE,
  //! An authentication frame, in data.
  WIFI_NL_EV_AUTH,
  //! An association response, in data.
  WIFI_NL_EV_ASSOC,
  //! The authentication or the association timed out.
  WIFI_NL_EV_TIMEOUT,
  //! A deauthentication or disassociation, sent or received, in data.
  WIFI_NL_EV_DEAUTH,
  //! An action frame, in data.
  WIFI_NL_EV_FRAME,
  //! The signal crossed the threshold: status 1 below, 0 above, signal.
  WIFI_NL_EV_SIGNAL,
  //! A management frame given was sent: status 1 if acknowledged, the frame in data.
  WIFI_NL_EV_TX_STATUS,
};

struct wifi_nl_event {
  enum wifi_nl_event_type type;
  int status;
  uint8_t addr[WIFI_NL_ADDR_LEN];
  uint16_t freq;
  int8_t signal;
  uint16_t capability;
  size_t len;
  uint8_t data[WIFI_NL_FRAME_MAX];
};

//! Whether an interface was given and is driven.
bool wifi_nl_bottom_attached(void);

//! Brings the interface up as a station, with @p addr or its own, and gets its address.
int wifi_nl_bottom_start(const uint8_t *addr, uint8_t addr_out[WIFI_NL_ADDR_LEN]);

//! Brings the interface down, dropping what is queued.
void wifi_nl_bottom_stop(void);

//! Starts a scan of the given SSID, or of every network without one, on the given channels or
//! all of them.
int wifi_nl_bottom_scan(const uint8_t *ssid, size_t ssid_len, const uint16_t *freqs,
                        size_t num_freqs, bool passive);

//! Authenticates, with the open system or with SAE, whose frame body from the transaction
//! sequence number on is in @p sae.
int wifi_nl_bottom_auth(const uint8_t bssid[WIFI_NL_ADDR_LEN], uint16_t freq, const uint8_t *ssid,
                        size_t ssid_len, bool sae, const uint8_t *sae_data, size_t sae_len);

//! Associates, or reassociates from @p prev_bssid, with the IEs of the request and the cipher
//! suite selectors, 0 for none.
int wifi_nl_bottom_assoc(const uint8_t bssid[WIFI_NL_ADDR_LEN], const uint8_t *prev_bssid,
                         uint16_t freq, const uint8_t *ssid, size_t ssid_len, const uint8_t *ies,
                         size_t ies_len, uint32_t pairwise, uint32_t group, bool mfp);

//! Deauthenticates, with an 802.11 reason code.
int wifi_nl_bottom_deauth(const uint8_t bssid[WIFI_NL_ADDR_LEN], uint16_t reason);

//! Sends a management frame, on the channel joined or of the access point, and tells when it
//! went with WIFI_NL_EV_TX_STATUS.
int wifi_nl_bottom_frame(const uint8_t *frame, size_t len);

//! Installs a key, for the peer @p mac or for the group without one, which an access point sends
//! group frames with if @p tx.
int wifi_nl_bottom_key(uint32_t cipher, uint8_t idx, const uint8_t *mac, const uint8_t *key,
                       size_t key_len, const uint8_t *seq, size_t seq_len, bool tx);

//! Becomes an access point sending the beacon given, with the cipher suite selectors of its
//! stations, 0 for an open network; or, already one, sends the new beacon.
int wifi_nl_bottom_start_ap(const uint8_t *ssid, size_t ssid_len, bool hidden, uint16_t freq,
                            uint16_t beacon_int, uint8_t dtim, const uint8_t *head,
                            size_t head_len, const uint8_t *tail, size_t tail_len,
                            uint32_t pairwise, uint32_t group);

//! Stops the access point, back to a station.
int wifi_nl_bottom_stop_ap(void);

//! Adds a station the access point accepted, with the HT capabilities element body or none.
int wifi_nl_bottom_new_station(const uint8_t mac[WIFI_NL_ADDR_LEN], uint16_t aid,
                               uint16_t capability, uint16_t listen_interval,
                               const uint8_t *rates, size_t num_rates, const uint8_t *ht_caps,
                               bool mfp);

//! Removes a station of the access point.
int wifi_nl_bottom_del_station(const uint8_t mac[WIFI_NL_ADDR_LEN]);

//! Opens or closes the port of the peer.
int wifi_nl_bottom_authorize(const uint8_t mac[WIFI_NL_ADDR_LEN], bool open);

//! Reports the signal crossing a threshold, in dBm, or nothing with 0.
int wifi_nl_bottom_signal_threshold(int threshold, int hysteresis);

//! Lets the radio sleep, or keeps it on.
int wifi_nl_bottom_power_save(bool enable);

//! Gets the signal and transmit rate of the link to the peer.
int wifi_nl_bottom_station(const uint8_t mac[WIFI_NL_ADDR_LEN], int8_t *signal,
                           uint32_t *rate_kbps);

//! Takes the next event: 0, or WIFI_NL_NONE without one.
int wifi_nl_bottom_next_event(struct wifi_nl_event *ev);

//! Takes the next received Ethernet frame: its length, WIFI_NL_NONE without one, or
//! WIFI_NL_TOO_BIG if it does not fit in @p len, dropping it.
int wifi_nl_bottom_recv(void *buf, size_t len);

//! Sends an Ethernet frame. Returns 0 or -1.
int wifi_nl_bottom_send(const void *buf, size_t len);

//! Events are waiting. Called by the bottom, from a thread of its own. Defined by the top.
void wifi_nl_event_ready(void);

//! Frames are waiting. Called by the bottom, from a thread of its own. Defined by the top.
void wifi_nl_rx_ready(void);
