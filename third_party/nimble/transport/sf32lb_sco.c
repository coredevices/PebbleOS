/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sf32lb_sco.h"

#include "sf32lb_ring.h"

#include <string.h>

#include <pbl/board.h>
#include <pbl/drivers/mbox.h>
#include <pbl/drivers/remoteproc/sf32lb.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>

// NOTE: transport.h needs os_mbuf.h to be included first
// clang-format off
#include <os/os_mbuf.h>
// clang-format on
#include <nimble/hci_common.h>
#include <nimble/transport.h>

PBL_LOG_MODULE_DECLARE(nimble, CONFIG_NIMBLE_LOG_LEVEL);

#ifndef CONFIG_SOC_SF32LB52
#error "The audio rings are where the LCPU ROM of the SF32LB52 keeps them"
#endif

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

// Synchronous Connection Complete, past the event header
#define SYNC_CONN_STATUS   0U
#define SYNC_CONN_HANDLE   1U
#define SYNC_CONN_RX_LEN   12U
#define SYNC_CONN_TX_LEN   14U
#define SYNC_CONN_AIR_MODE 16U
#define SYNC_CONN_LEN      17U

// Synchronous Connection Changed, past the event header
#define SYNC_CHG_STATUS 0U
#define SYNC_CHG_HANDLE 1U
#define SYNC_CHG_RX_LEN 5U
#define SYNC_CHG_TX_LEN 7U
#define SYNC_CHG_LEN    9U

// Command Complete, past the event header
#define CMD_COMPLETE_OPCODE 1U
#define CMD_COMPLETE_LEN    4U
#define HCI_RESET_OPCODE    BLE_HCI_OP(BLE_HCI_OGF_CTLR_BASEBAND, BLE_HCI_OCF_CB_RESET)

static PBL_MUTEX_DEFINE(s_lock);

static bool s_active;
static uint16_t s_handle;
static uint8_t s_air_mode;
// A packet as the controller hands it over, in bytes
static uint16_t s_frame_len;
// Times the rings were found out of step with the controller, and packets not sent
static unsigned int s_bad_frames;
static unsigned int s_tx_dropped;

static uintptr_t prv_mem(void) {
  return pbl_rproc_sf32lb_get_sram(BT_CONTROLLER)->base + AUDIO_MEM_OFFSET;
}

static volatile struct ring *prv_downlink(void) {
  return (volatile struct ring *)(prv_mem() + AUDIO_DOWNLINK_RING);
}

static volatile struct ring *prv_uplink(void) {
  return (volatile struct ring *)(prv_mem() + AUDIO_UPLINK_RING);
}

static uint8_t *prv_pool(uint32_t offset) {
  return (uint8_t *)(prv_mem() + offset);
}

static void prv_ring_reset(volatile struct ring *ring, uint32_t pool) {
  ring->rd_buf = (uint32_t)(prv_mem() + pool);
  ring->wr_buf = (uint32_t)(prv_mem() + pool);
  ring->rd_idx = 0U;
  ring->wr_idx = 0U;
  ring->size = (int16_t)AUDIO_POOL_SIZE;
}

static void prv_rings_reset(void) {
  prv_ring_reset(prv_downlink(), AUDIO_DOWNLINK_POOL);
  prv_ring_reset(prv_uplink(), AUDIO_UPLINK_POOL);
  pbl_wmb();
}

// Copies out of a pool from an index within it
static void prv_ring_peek(const uint8_t *pool, uint32_t rd, uint8_t *data, uint32_t len) {
  uint32_t idx = PBL_FIELD_GET(RING_IDX_MASK, rd);
  uint32_t first = PBL_MIN(len, AUDIO_POOL_SIZE - idx);

  memcpy(data, &pool[idx], first);
  memcpy(&data[first], pool, len - first);
}

static void prv_bad_frame(uint32_t a, uint32_t b) {
  if (s_bad_frames++ == 0U) {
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

static void prv_mbox_rx(const struct pbl_mbox_client *cl, const void *msg) {
  nimble_hci__sf32lb_wake();
}

static const struct pbl_mbox_client s_mbox_cl = {
  .rx_callback = prv_mbox_rx,
};

static void prv_stop(void) {
  if (!s_active) {
    return;
  }

  if (s_bad_frames != 0U || s_tx_dropped != 0U) {
    PBL_LOG_WRN("Audio of connection %u: out of step %u times, %u packets not sent", s_handle,
                s_bad_frames, s_tx_dropped);
  }

  s_active = false;
  prv_rings_reset();
  pbl_rproc_sf32lb_sram_put(BT_CONTROLLER);
}

void nimble_hci__sf32lb_sco_event(const struct ble_hci_ev *ev) {
  const uint8_t *data = ev->data;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  switch (ev->opcode) {
    case BLE_HCI_EVCODE_SYNCH_CONN_COMP: {
      uint16_t rx_len, tx_len, frame_len;

      if (ev->length < SYNC_CONN_LEN || data[SYNC_CONN_STATUS] != 0U || s_active) {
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
      pbl_rproc_sf32lb_sram_get(BT_CONTROLLER);
      s_handle = pbl_get_le16(&data[SYNC_CONN_HANDLE]);
      s_air_mode = data[SYNC_CONN_AIR_MODE];
      s_frame_len = frame_len;
      s_bad_frames = 0U;
      s_tx_dropped = 0U;
      s_active = true;
      PBL_LOG_DBG("Audio of connection %u: %u bytes a packet", s_handle, s_frame_len);
      break;
    }
    case BLE_HCI_EVCODE_SYNCH_CONN_CHG: {
      uint16_t rx_len, tx_len, frame_len;

      if (ev->length < SYNC_CHG_LEN || data[SYNC_CHG_STATUS] != 0U || !s_active ||
          pbl_get_le16(&data[SYNC_CHG_HANDLE]) != s_handle) {
        break;
      }

      rx_len = pbl_get_le16(&data[SYNC_CHG_RX_LEN]);
      tx_len = pbl_get_le16(&data[SYNC_CHG_TX_LEN]);
      frame_len = prv_frame_len(s_air_mode, rx_len, tx_len);
      if (frame_len == 0U) {
        PBL_LOG_ERR("Synchronous connection left without audio: lengths %u/%u", rx_len, tx_len);
        prv_stop();
        break;
      }

      if (frame_len != s_frame_len) {
        s_frame_len = frame_len;
        PBL_LOG_DBG("Audio of connection %u: now %u bytes a packet", s_handle, s_frame_len);
      }
      break;
    }
    case BLE_HCI_EVCODE_COMMAND_COMPLETE:
      // The controller forgets the rings when it resets
      if (ev->length >= CMD_COMPLETE_LEN &&
          pbl_get_le16(&data[CMD_COMPLETE_OPCODE]) == HCI_RESET_OPCODE) {
        prv_stop();
        pbl_rproc_sf32lb_sram_get(BT_CONTROLLER);
        prv_rings_reset();
        pbl_rproc_sf32lb_sram_put(BT_CONTROLLER);
      }
      break;
    case BLE_HCI_EVCODE_DISCONN_CMP:
      if (ev->length >= 3U && data[0] == 0U && s_active && pbl_get_le16(&data[1]) == s_handle) {
        prv_stop();
      }
      break;
    case BLE_HCI_EVCODE_HW_ERROR:
      prv_stop();
      break;
    default:
      break;
  }

  pbl_mutex_unlock(&s_lock);
}

// Takes a packet out of the downlink ring, as HCI synchronous data
static size_t prv_receive(uint8_t *pkt) {
  volatile struct ring *ring = prv_downlink();
  const uint8_t *pool = prv_pool(AUDIO_DOWNLINK_POOL);
  uint8_t hdr[FRAME_HDR_LEN];
  uint32_t rd, wr, used;
  size_t len = 0U;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!s_active) {
    goto out;
  }

  pbl_rmb();
  rd = ring->rd_idx;
  wr = ring->wr_idx;
  if (!nimble_hci__ring_valid(wr, AUDIO_POOL_SIZE)) {
    prv_bad_frame(rd, wr);
    goto out;
  }
  if (!nimble_hci__ring_valid(rd, AUDIO_POOL_SIZE)) {
    prv_bad_frame(rd, wr);
    ring->rd_idx = wr;
    goto out;
  }

  used = nimble_hci__ring_used(rd, wr, AUDIO_POOL_SIZE);
  if (used < FRAME_HDR_LEN) {
    goto out;
  }

  prv_ring_peek(pool, rd, hdr, sizeof(hdr));
  if (hdr[0] != s_frame_len || hdr[1] > FRAME_STATUS_MAX) {
    // Start over from what the controller writes next
    prv_bad_frame(hdr[0], hdr[1]);
    ring->rd_idx = wr;
    goto out;
  }

  if (used < FRAME_HDR_LEN + s_frame_len) {
    goto out;
  }

  rd = nimble_hci__ring_advance(rd, FRAME_HDR_LEN, AUDIO_POOL_SIZE);
  prv_ring_peek(pool, rd, &pkt[SCO_HDR_LEN], s_frame_len);
  pbl_mb();
  ring->rd_idx = nimble_hci__ring_advance(rd, s_frame_len, AUDIO_POOL_SIZE);

  pbl_put_le16(s_handle | ((uint16_t)hdr[1] << SCO_STATUS_SHIFT), pkt);
  pkt[2] = (uint8_t)s_frame_len;
  len = SCO_HDR_LEN + s_frame_len;

out:
  pbl_mutex_unlock(&s_lock);

  return len;
}

bool nimble_hci__sf32lb_sco_poll(void) {
  uint8_t pkt[SCO_HDR_LEN + SCO_MAX_DATA_LEN];
  const size_t len = prv_receive(pkt);

  if (len == 0U) {
    return false;
  }

  (void)ble_transport_to_hs_sco(pkt, (uint16_t)len);

  return true;
}

int ble_transport_to_ll_sco_impl(const uint8_t *pkt, uint16_t len) {
  volatile struct ring *ring = prv_uplink();
  uint8_t *pool = prv_pool(AUDIO_UPLINK_POOL);
  uint32_t rd, wr, idx, first, used;
  int ret = 0;

  if (len < SCO_HDR_LEN || len != SCO_HDR_LEN + pkt[2]) {
    return BLE_ERR_INV_HCI_CMD_PARMS;
  }

  pkt += SCO_HDR_LEN;
  len -= SCO_HDR_LEN;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!s_active) {
    ret = BLE_ERR_UNK_CONN_ID;
    goto out;
  }

  rd = ring->rd_idx;
  wr = ring->wr_idx;
  if (!nimble_hci__ring_valid(rd, AUDIO_POOL_SIZE)) {
    prv_bad_frame(rd, wr);
    s_tx_dropped++;
    ret = BLE_ERR_MEM_CAPACITY;
    goto out;
  }
  if (!nimble_hci__ring_valid(wr, AUDIO_POOL_SIZE)) {
    prv_bad_frame(rd, wr);
    wr = rd;
  }

  used = nimble_hci__ring_used(rd, wr, AUDIO_POOL_SIZE);
  if (used >= UPLINK_PACKETS_MAX * (uint32_t)len || AUDIO_POOL_SIZE - used < len) {
    s_tx_dropped++;
    ret = BLE_ERR_MEM_CAPACITY;
    goto out;
  }

  idx = PBL_FIELD_GET(RING_IDX_MASK, wr);
  first = PBL_MIN((uint32_t)len, AUDIO_POOL_SIZE - idx);
  memcpy(&pool[idx], pkt, first);
  memcpy(pool, &pkt[first], len - first);

  pbl_wmb();
  ring->wr_idx = nimble_hci__ring_advance(wr, len, AUDIO_POOL_SIZE);

out:
  pbl_mutex_unlock(&s_lock);

  return ret;
}

void nimble_hci__sf32lb_sco_init(void) {
  int ret;

  pbl_rproc_sf32lb_sram_get(BT_CONTROLLER);
  prv_rings_reset();
  pbl_rproc_sf32lb_sram_put(BT_CONTROLLER);

  // The LCPU rings for each packet it received
  ret = pbl_mbox_request(pbl_rproc_sf32lb_get_audio_rx_chan(BT_CONTROLLER), &s_mbox_cl);
  PBL_ASSERT(ret == 0, "Audio RX doorbell request failed (%d)", ret);

  ret = pbl_mbox_request(pbl_rproc_sf32lb_get_audio_tx_chan(BT_CONTROLLER), &s_mbox_cl);
  PBL_ASSERT(ret == 0, "Audio TX doorbell request failed (%d)", ret);
}
