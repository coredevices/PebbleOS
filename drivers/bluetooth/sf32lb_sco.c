/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sf32lb_priv.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/remoteproc/sf32lb.h>
#include <pbl/kernel/barrier.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>

PBL_LOG_MODULE_DECLARE(driver_bt_hci_sf32lb, CONFIG_DRIVER_BT_HCI_LOG_LEVEL);

// Audio memory the LCPU ROM shares, in its SRAM region: a ring each way, then their pools
#define AUDIO_MEM_OFFSET    0xe000U
#define AUDIO_DOWNLINK_RING 0x00U
#define AUDIO_UPLINK_RING   0x20U
#define AUDIO_DOWNLINK_POOL 0x50U
#define AUDIO_POOL_SIZE     460U
#define AUDIO_UPLINK_POOL   (AUDIO_DOWNLINK_POOL + AUDIO_POOL_SIZE)

// Packets left waiting for the controller in the uplink ring: one more is not sent, as the
// microphone would be late by all of them from then on
#define UPLINK_PACKETS_MAX 2U

// Each received packet comes behind a header: length, HCI packet status, two unused bytes
#define FRAME_HDR_LEN    4U
#define FRAME_STATUS_MAX 3U

#define SCO_HDR_LEN      3U
#define SCO_MAX_DATA_LEN 255U
#define SCO_STATUS_SHIFT 12U

#define AIR_MODE_CVSD        0x02U
#define AIR_MODE_TRANSPARENT 0x03U

#define EVT_DISCONN_CMP   0x05U
#define EVT_CMD_COMPLETE  0x0eU
#define EVT_HW_ERROR      0x10U
#define EVT_SYNC_CONN_CMP 0x2cU
#define EVT_SYNC_CONN_CHG 0x2dU

// Synchronous Connection Complete
#define SYNC_CONN_STATUS   0U
#define SYNC_CONN_HANDLE   1U
#define SYNC_CONN_RX_LEN   12U
#define SYNC_CONN_TX_LEN   14U
#define SYNC_CONN_AIR_MODE 16U
#define SYNC_CONN_LEN      17U

// Synchronous Connection Changed
#define SYNC_CHG_STATUS 0U
#define SYNC_CHG_HANDLE 1U
#define SYNC_CHG_RX_LEN 5U
#define SYNC_CHG_TX_LEN 7U
#define SYNC_CHG_LEN    9U

// Command Complete
#define CMD_COMPLETE_OPCODE 1U
#define CMD_COMPLETE_LEN    4U
#define HCI_RESET_OPCODE    0x0c03U

static uintptr_t prv_mem(const struct pbl_bt_hci_sf32lb *sf) {
  return pbl_rproc_sf32lb_get_sram(sf->lcpu)->base + AUDIO_MEM_OFFSET;
}

static volatile struct ring *prv_downlink(const struct pbl_bt_hci_sf32lb *sf) {
  return (volatile struct ring *)(prv_mem(sf) + AUDIO_DOWNLINK_RING);
}

static volatile struct ring *prv_uplink(const struct pbl_bt_hci_sf32lb *sf) {
  return (volatile struct ring *)(prv_mem(sf) + AUDIO_UPLINK_RING);
}

static uint8_t *prv_pool(const struct pbl_bt_hci_sf32lb *sf, uint32_t offset) {
  return (uint8_t *)(prv_mem(sf) + offset);
}

static void prv_ring_reset(const struct pbl_bt_hci_sf32lb *sf, volatile struct ring *ring,
                           uint32_t pool) {
  ring->rd_buf = (uint32_t)(prv_mem(sf) + pool);
  ring->wr_buf = (uint32_t)(prv_mem(sf) + pool);
  ring->rd_idx = 0U;
  ring->wr_idx = 0U;
  ring->size = (int16_t)AUDIO_POOL_SIZE;
}

static void prv_rings_reset(const struct pbl_bt_hci_sf32lb *sf) {
  prv_ring_reset(sf, prv_downlink(sf), AUDIO_DOWNLINK_POOL);
  prv_ring_reset(sf, prv_uplink(sf), AUDIO_UPLINK_POOL);
  pbl_wmb();
}

// Copies out of a pool from an index within it
static void prv_ring_peek(const uint8_t *pool, uint32_t rd, uint8_t *data, uint32_t len) {
  uint32_t idx = PBL_FIELD_GET(RING_IDX_MASK, rd);
  uint32_t first = PBL_MIN(len, AUDIO_POOL_SIZE - idx);

  memcpy(data, &pool[idx], first);
  memcpy(&data[first], pool, len - first);
}

static void prv_bad_frame(struct pbl_bt_hci_sf32lb_sco *sco, uint32_t a, uint32_t b) {
  if (sco->bad_frames++ == 0U) {
    PBL_LOG_WRN("Audio out of step with the controller: %x %x", (unsigned int)a, (unsigned int)b);
  }
}

// The length of a packet as the controller hands it over, 0 if it cannot be carried
static uint16_t prv_frame_len(uint8_t air_mode, uint16_t rx_len, uint16_t tx_len) {
  uint32_t frame_len;

  if ((air_mode != AIR_MODE_CVSD && air_mode != AIR_MODE_TRANSPARENT) || rx_len != tx_len ||
      rx_len == 0U) {
    return 0U;
  }

  // The controller codes CVSD itself, into samples that take twice the room; transparent data
  // comes as it is on air, for the host to code
  frame_len = air_mode == AIR_MODE_CVSD ? 2U * rx_len : rx_len;

  return frame_len > SCO_MAX_DATA_LEN ? 0U : (uint16_t)frame_len;
}

static void prv_stop(const struct pbl_bt_hci_sf32lb *sf) {
  struct pbl_bt_hci_sf32lb_sco *sco = &sf->state->sco;

  if (!sco->active) {
    return;
  }

  if (sco->bad_frames != 0U || sco->tx_dropped != 0U) {
    PBL_LOG_WRN("Audio of connection %u: out of step %u times, %u packets not sent", sco->handle,
                sco->bad_frames, sco->tx_dropped);
  }

  sco->active = false;
  prv_rings_reset(sf);
  pbl_rproc_sf32lb_sram_put(sf->lcpu);
}

void pbl_bt_hci_sf32lb__sco_start(const struct pbl_bt_hci_sf32lb *sf) {
  sf->state->sco = (struct pbl_bt_hci_sf32lb_sco){0};

  pbl_rproc_sf32lb_sram_get(sf->lcpu);
  prv_rings_reset(sf);
  pbl_rproc_sf32lb_sram_put(sf->lcpu);
}

void pbl_bt_hci_sf32lb__sco_event(const struct pbl_bt_hci_sf32lb *sf, uint8_t code,
                                  const uint8_t *data, uint8_t len) {
  struct pbl_bt_hci_sf32lb_sco *sco = &sf->state->sco;
  uint16_t rx_len, tx_len, frame_len;

  switch (code) {
    case EVT_SYNC_CONN_CMP:
      if (len < SYNC_CONN_LEN || data[SYNC_CONN_STATUS] != 0U || sco->active) {
        break;
      }

      rx_len = pbl_get_le16(&data[SYNC_CONN_RX_LEN]);
      tx_len = pbl_get_le16(&data[SYNC_CONN_TX_LEN]);
      frame_len = prv_frame_len(data[SYNC_CONN_AIR_MODE], rx_len, tx_len);
      if (frame_len == 0U) {
        PBL_LOG_ERR("Synchronous connection without audio: air mode %u, lengths %u/%u",
                    data[SYNC_CONN_AIR_MODE], rx_len, tx_len);
        break;
      }

      // LPSYS stays awake for the call: the rings are read and written all along
      pbl_rproc_sf32lb_sram_get(sf->lcpu);
      sco->handle = pbl_get_le16(&data[SYNC_CONN_HANDLE]);
      sco->air_mode = data[SYNC_CONN_AIR_MODE];
      sco->frame_len = frame_len;
      sco->bad_frames = 0U;
      sco->tx_dropped = 0U;
      sco->active = true;
      PBL_LOG_DBG("Audio of connection %u: %u bytes a packet", sco->handle, sco->frame_len);
      break;
    case EVT_SYNC_CONN_CHG:
      if (len < SYNC_CHG_LEN || data[SYNC_CHG_STATUS] != 0U || !sco->active ||
          pbl_get_le16(&data[SYNC_CHG_HANDLE]) != sco->handle) {
        break;
      }

      rx_len = pbl_get_le16(&data[SYNC_CHG_RX_LEN]);
      tx_len = pbl_get_le16(&data[SYNC_CHG_TX_LEN]);
      frame_len = prv_frame_len(sco->air_mode, rx_len, tx_len);
      if (frame_len == 0U) {
        PBL_LOG_ERR("Synchronous connection left without audio: lengths %u/%u", rx_len, tx_len);
        prv_stop(sf);
        break;
      }

      if (frame_len != sco->frame_len) {
        sco->frame_len = frame_len;
        PBL_LOG_DBG("Audio of connection %u: now %u bytes a packet", sco->handle, sco->frame_len);
      }
      break;
    case EVT_CMD_COMPLETE:
      // The controller forgets the rings when it resets
      if (len >= CMD_COMPLETE_LEN && pbl_get_le16(&data[CMD_COMPLETE_OPCODE]) == HCI_RESET_OPCODE) {
        prv_stop(sf);
        pbl_rproc_sf32lb_sram_get(sf->lcpu);
        prv_rings_reset(sf);
        pbl_rproc_sf32lb_sram_put(sf->lcpu);
      }
      break;
    case EVT_DISCONN_CMP:
      if (len >= 3U && data[0] == 0U && sco->active && pbl_get_le16(&data[1]) == sco->handle) {
        prv_stop(sf);
      }
      break;
    case EVT_HW_ERROR:
      prv_stop(sf);
      break;
    default:
      break;
  }
}

size_t pbl_bt_hci_sf32lb__sco_receive(const struct pbl_bt_hci_sf32lb *sf, uint8_t *pkt) {
  struct pbl_bt_hci_sf32lb_sco *sco = &sf->state->sco;
  volatile struct ring *ring = prv_downlink(sf);
  const uint8_t *pool = prv_pool(sf, AUDIO_DOWNLINK_POOL);
  uint8_t hdr[FRAME_HDR_LEN];
  uint32_t rd, wr, used;

  if (!sco->active) {
    return 0U;
  }

  pbl_rmb();
  rd = ring->rd_idx;
  wr = ring->wr_idx;
  if (!ring_valid(wr, AUDIO_POOL_SIZE)) {
    prv_bad_frame(sco, rd, wr);
    return 0U;
  }
  if (!ring_valid(rd, AUDIO_POOL_SIZE)) {
    prv_bad_frame(sco, rd, wr);
    ring->rd_idx = wr;
    return 0U;
  }

  used = ring_used(rd, wr, AUDIO_POOL_SIZE);
  if (used < FRAME_HDR_LEN) {
    return 0U;
  }

  prv_ring_peek(pool, rd, hdr, sizeof(hdr));
  if (hdr[0] != sco->frame_len || hdr[1] > FRAME_STATUS_MAX) {
    // Start over from what the controller writes next
    prv_bad_frame(sco, hdr[0], hdr[1]);
    ring->rd_idx = wr;
    return 0U;
  }

  if (used < FRAME_HDR_LEN + sco->frame_len) {
    return 0U;
  }

  rd = ring_advance(rd, FRAME_HDR_LEN, AUDIO_POOL_SIZE);
  prv_ring_peek(pool, rd, &pkt[1U + SCO_HDR_LEN], sco->frame_len);
  pbl_mb();
  ring->rd_idx = ring_advance(rd, sco->frame_len, AUDIO_POOL_SIZE);

  pkt[0] = PBL_BT_HCI_H4_SCO;
  pbl_put_le16(sco->handle | ((uint16_t)hdr[1] << SCO_STATUS_SHIFT), &pkt[1]);
  pkt[3] = (uint8_t)sco->frame_len;

  return 1U + SCO_HDR_LEN + sco->frame_len;
}

int pbl_bt_hci_sf32lb__sco_send(const struct pbl_bt_hci_sf32lb *sf, const uint8_t *pkt,
                                size_t len) {
  struct pbl_bt_hci_sf32lb_sco *sco = &sf->state->sco;
  volatile struct ring *ring = prv_uplink(sf);
  uint8_t *pool = prv_pool(sf, AUDIO_UPLINK_POOL);
  uint32_t rd, wr, idx, first, used;

  if (len < SCO_HDR_LEN || len != SCO_HDR_LEN + pkt[2]) {
    return -EINVAL;
  }

  pkt += SCO_HDR_LEN;
  len -= SCO_HDR_LEN;

  if (!sco->active) {
    return -ENOTCONN;
  }

  rd = ring->rd_idx;
  wr = ring->wr_idx;
  if (!ring_valid(rd, AUDIO_POOL_SIZE)) {
    prv_bad_frame(sco, rd, wr);
    sco->tx_dropped++;
    return -ENOBUFS;
  }
  if (!ring_valid(wr, AUDIO_POOL_SIZE)) {
    prv_bad_frame(sco, rd, wr);
    wr = rd;
  }

  used = ring_used(rd, wr, AUDIO_POOL_SIZE);
  if (used >= UPLINK_PACKETS_MAX * (uint32_t)len || AUDIO_POOL_SIZE - used < len) {
    sco->tx_dropped++;
    return -ENOBUFS;
  }

  idx = PBL_FIELD_GET(RING_IDX_MASK, wr);
  first = PBL_MIN((uint32_t)len, AUDIO_POOL_SIZE - idx);
  memcpy(&pool[idx], pkt, first);
  memcpy(pool, &pkt[first], len - first);

  pbl_wmb();
  ring->wr_idx = ring_advance(wr, len, AUDIO_POOL_SIZE);

  return 0;
}
