/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

// Host end of the SocketCAN controller: a Linux CAN interface named with -n, whose frames a
// thread of its own queues for the firmware.

#define SOCKETCAN_FRAME_IDE 0x01
#define SOCKETCAN_FRAME_RTR 0x02
#define SOCKETCAN_FRAME_FDF 0x04
#define SOCKETCAN_FRAME_BRS 0x08
#define SOCKETCAN_FRAME_ESI 0x10

#define SOCKETCAN_MAX_LEN 64

struct socketcan_frame {
  uint32_t id;
  uint8_t flags;
  uint8_t len;
  uint8_t data[SOCKETCAN_MAX_LEN];
};

//! Whether an interface was given and opened.
bool socketcan_bottom_attached(void);

//! Takes CAN FD frames, or not. Returns 0 or -1.
int socketcan_bottom_setup(bool fd);

//! Drops the queued frames.
void socketcan_bottom_flush(void);

//! Takes the next queued frame. Returns 1, or 0 without one.
int socketcan_bottom_recv(struct socketcan_frame *frame);

//! Queues a frame sent as received, without sending it. Returns 0 or -1 when full.
int socketcan_bottom_loop(const struct socketcan_frame *frame);

//! Sends a frame. Returns 0 or -1.
int socketcan_bottom_send(const struct socketcan_frame *frame);

//! Has the thread call socketcan_ready() soon. Any thread.
void socketcan_bottom_kick(void);

//! Frames or completions are waiting. Called by the bottom, from a thread of its own.
void socketcan_ready(void);
