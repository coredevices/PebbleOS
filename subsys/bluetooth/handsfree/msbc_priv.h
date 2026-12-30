/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/* A wideband frame on air: a header, the coded samples and a spare byte */
#define PBL_BT_HANDSFREE_MSBC_FRAME_LEN  60U
#define PBL_BT_HANDSFREE_MSBC_HEADER_LEN 2U

/*
 * Takes a frame, or tells that the time of one went by without one.
 *
 * coded: the coded samples, past the header, or nullptr for a frame to make up.
 * Returns whether the coded samples were a frame; ignored for one to make up.
 */
typedef bool pbl_bt_handsfree__msbc_frame_fn(const uint8_t *coded, void *arg);

/* Finds the frames in the stream of a call */
struct pbl_bt_handsfree_msbc {
  uint8_t frame[PBL_BT_HANDSFREE_MSBC_FRAME_LEN];
  size_t len;
  /* Bytes that went by out of a frame */
  size_t lost;
  uint8_t count;
  pbl_bt_handsfree__msbc_frame_fn *fn;
  void *arg;
};

void pbl_bt_handsfree__msbc_init(struct pbl_bt_handsfree_msbc *msbc,
                                 pbl_bt_handsfree__msbc_frame_fn *fn, void *arg);

/*
 * Takes the data of a packet, which need not hold a whole frame, and gives the frames out: one,
 * found or to make up, for every frame length of data.
 */
void pbl_bt_handsfree__msbc_rx(struct pbl_bt_handsfree_msbc *msbc, const uint8_t *data, size_t len,
                               bool good);

/* Writes the header of the next frame to send */
void pbl_bt_handsfree__msbc_header(struct pbl_bt_handsfree_msbc *msbc, uint8_t *frame);
