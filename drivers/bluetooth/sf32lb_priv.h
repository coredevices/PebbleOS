/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/bt_hci/sf32lb.h>
#include <pbl/util/bits.h>

// Byte ring the LCPU ROM shares with the HCPU. Indexes: offset in the upper half, a mirror flag
// toggled on each wrap in the lower half (same offset: empty if mirrors match, full otherwise).
struct ring {
  uint32_t rd_buf;
  uint32_t wr_buf;
  uint32_t rd_idx;
  uint32_t wr_idx;
  int16_t size;
};

static_assert(sizeof(struct ring) == 20U);

#define RING_IDX_MASK    PBL_GENMASK(31, 16)
#define RING_MIRROR_MASK PBL_GENMASK(15, 0)

// Whether an index is within a pool: the other side writes its own
static inline bool ring_valid(uint32_t ptr, uint32_t size) {
  return PBL_FIELD_GET(RING_IDX_MASK, ptr) < size;
}

static inline uint32_t ring_used(uint32_t rd, uint32_t wr, uint32_t size) {
  uint32_t rd_idx = PBL_FIELD_GET(RING_IDX_MASK, rd);
  uint32_t wr_idx = PBL_FIELD_GET(RING_IDX_MASK, wr);

  if (rd_idx == wr_idx) {
    return ((rd ^ wr) & RING_MIRROR_MASK) == 0U ? 0U : size;
  }

  return (wr_idx > rd_idx) ? (wr_idx - rd_idx) : (size - (rd_idx - wr_idx));
}

static inline uint32_t ring_advance(uint32_t ptr, uint32_t len, uint32_t size) {
  uint32_t idx = PBL_FIELD_GET(RING_IDX_MASK, ptr) + len;
  uint32_t mirror = PBL_FIELD_GET(RING_MIRROR_MASK, ptr);

  if (idx >= size) {
    idx -= size;
    mirror ^= RING_MIRROR_MASK;
  }

  return PBL_FIELD_PREP(RING_IDX_MASK, idx) | mirror;
}

// The audio of synchronous connections, on the SF32LB52. Called with interrupts locked.

// Set the audio rings up, once the LCPU runs
void pbl_bt_hci_sf32lb__sco_start(const struct pbl_bt_hci_sf32lb *sf);

// Follow the synchronous connection from an event of the controller
void pbl_bt_hci_sf32lb__sco_event(const struct pbl_bt_hci_sf32lb *sf, uint8_t code,
                                  const uint8_t *params, uint8_t len);

// Take one received audio packet, as an H4 packet into pkt; 0 if there is none
size_t pbl_bt_hci_sf32lb__sco_receive(const struct pbl_bt_hci_sf32lb *sf, uint8_t *pkt);

// Send one audio packet, past its H4 type
int pbl_bt_hci_sf32lb__sco_send(const struct pbl_bt_hci_sf32lb *sf, const uint8_t *pkt, size_t len);
