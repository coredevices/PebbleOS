/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

// Host end of the TAP Ethernet controllers: each a Linux TAP interface named with -e, the first
// given for the first controller, whose frames a thread of its own queues for the firmware.

#define ETH_TAP_MAX      2
#define ETH_TAP_ADDR_LEN 6

#define ETH_TAP_NONE    (-1)
#define ETH_TAP_TOO_BIG (-2)

//! Whether an interface was given and opened.
bool eth_tap_bottom_attached(int idx);

//! MAC address, derived from the interface name before the firmware starts. Defined by the top.
extern uint8_t eth_tap_addr[ETH_TAP_MAX][ETH_TAP_ADDR_LEN];

//! Drops the queued frames.
void eth_tap_bottom_flush(int idx);

//! Takes the next queued frame: its length, ETH_TAP_NONE without one, or ETH_TAP_TOO_BIG if it
//! does not fit in @p len, dropping it.
int eth_tap_bottom_recv(int idx, void *buf, size_t len);

//! Sends a frame. Returns 0 or -1.
int eth_tap_bottom_send(int idx, const void *buf, size_t len);

//! Frames are waiting. Called by the bottom, from a thread of its own, when the queue was empty.
void eth_tap_rx_ready(int idx);
