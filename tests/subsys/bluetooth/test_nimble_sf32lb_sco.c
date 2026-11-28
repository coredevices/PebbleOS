/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sf32lb_ring.h"
#include "sf32lb_sco.h"

#include <stdint.h>
#include <string.h>

#include <pbl/device.h>
#include <pbl/drivers/mbox.h>
#include <pbl/drivers/remoteproc.h>
#include <pbl/drivers/remoteproc/sf32lb.h>

#include <clar.h>
// clang-format off
#include <os/os_mbuf.h>
// clang-format on
#include <nimble/hci_common.h>
#include <nimble/transport.h>

/* The memory the controller shares: a ring each way, then their pools */
#define MEM_OFFSET    0xe000U
#define DOWNLINK_RING 0x00U
#define UPLINK_RING   0x20U
#define DOWNLINK_POOL 0x50U
#define POOL_SIZE     460U
#define UPLINK_POOL   (DOWNLINK_POOL + POOL_SIZE)
#define MEM_SIZE      (UPLINK_POOL + POOL_SIZE)

#define HANDLE          0x0042U
#define AIR_CVSD        0x02U
#define AIR_TRANSPARENT 0x03U
#define AIR_ALAW        0x01U

const struct pbl_rproc *const BT_CONTROLLER = nullptr;

/* Aligned as the words the rings are made of */
static union {
  uint32_t words[(MEM_OFFSET + MEM_SIZE + 3U) / 4U];
  uint8_t bytes[MEM_OFFSET + MEM_SIZE];
} s_sram_mem;
#define s_sram s_sram_mem.bytes
static struct pbl_mem_region s_region;
static struct pbl_mbox_chan s_chan;
static int s_sram_users;

static uint8_t s_pkt[4][3U + 255U];
static uint16_t s_pkt_len[4];
static unsigned int s_pkts;

const struct pbl_mem_region *pbl_rproc_sf32lb_get_sram(const struct pbl_rproc *rproc) {
  return &s_region;
}

void pbl_rproc_sf32lb_sram_get(const struct pbl_rproc *rproc) {
  s_sram_users++;
}

void pbl_rproc_sf32lb_sram_put(const struct pbl_rproc *rproc) {
  cl_assert(s_sram_users > 0);
  s_sram_users--;
}

const struct pbl_mbox_chan *pbl_rproc_sf32lb_get_audio_tx_chan(const struct pbl_rproc *rproc) {
  return &s_chan;
}

const struct pbl_mbox_chan *pbl_rproc_sf32lb_get_audio_rx_chan(const struct pbl_rproc *rproc) {
  return &s_chan;
}

int pbl_mbox_request(const struct pbl_mbox_chan *chan, const struct pbl_mbox_client *cl) {
  return 0;
}

void nimble_hci__sf32lb_wake(void) {
}

int ble_transport_to_hs_sco_impl(const uint8_t *pkt, uint16_t len) {
  cl_assert(s_pkts < 4U);
  cl_assert(len <= sizeof(s_pkt[0]));
  memcpy(s_pkt[s_pkts], pkt, len);
  s_pkt_len[s_pkts++] = len;

  return 0;
}

static struct ring *prv_ring(uint32_t offset) {
  return (struct ring *)&s_sram[MEM_OFFSET + offset];
}

static uint8_t *prv_pool(uint32_t offset) {
  return &s_sram[MEM_OFFSET + offset];
}

/* The controller */

static void prv_write(const uint8_t *data, size_t len) {
  struct ring *ring = prv_ring(DOWNLINK_RING);

  for (size_t i = 0U; i < len; i++) {
    prv_pool(DOWNLINK_POOL)[PBL_FIELD_GET(RING_IDX_MASK, ring->wr_idx)] = data[i];
    ring->wr_idx = nimble_hci__ring_advance(ring->wr_idx, 1U, POOL_SIZE);
  }
}

static void prv_frame(uint8_t len, uint8_t status, uint8_t fill) {
  const uint8_t hdr[] = {len, status, 0U, 0U};
  uint8_t data[255];

  for (size_t i = 0U; i < len; i++) {
    data[i] = (uint8_t)(fill + i);
  }
  prv_write(hdr, sizeof(hdr));
  prv_write(data, len);
}

static size_t prv_read(uint8_t *data, size_t len) {
  struct ring *ring = prv_ring(UPLINK_RING);
  size_t got = 0U;

  while (got < len && nimble_hci__ring_used(ring->rd_idx, ring->wr_idx, POOL_SIZE) > 0U) {
    data[got++] = prv_pool(UPLINK_POOL)[PBL_FIELD_GET(RING_IDX_MASK, ring->rd_idx)];
    ring->rd_idx = nimble_hci__ring_advance(ring->rd_idx, 1U, POOL_SIZE);
  }

  return got;
}

static void prv_event(uint8_t code, const uint8_t *data, uint8_t len) {
  uint8_t buf[2U + 32U] = {code, len};

  memcpy(&buf[2], data, len);
  nimble_hci__sf32lb_sco_event((const struct ble_hci_ev *)buf);
}

static void prv_connected(uint8_t air_mode, uint16_t rx_len, uint16_t tx_len) {
  uint8_t data[17] = {0};

  data[1] = (uint8_t)HANDLE;
  data[2] = (uint8_t)(HANDLE >> 8);
  data[12] = (uint8_t)rx_len;
  data[13] = (uint8_t)(rx_len >> 8);
  data[14] = (uint8_t)tx_len;
  data[15] = (uint8_t)(tx_len >> 8);
  data[16] = air_mode;
  prv_event(BLE_HCI_EVCODE_SYNCH_CONN_COMP, data, sizeof(data));
}

static void prv_changed(uint16_t rx_len, uint16_t tx_len) {
  uint8_t data[9] = {0};

  data[1] = (uint8_t)HANDLE;
  data[2] = (uint8_t)(HANDLE >> 8);
  data[5] = (uint8_t)rx_len;
  data[6] = (uint8_t)(rx_len >> 8);
  data[7] = (uint8_t)tx_len;
  data[8] = (uint8_t)(tx_len >> 8);
  prv_event(BLE_HCI_EVCODE_SYNCH_CONN_CHG, data, sizeof(data));
}

static void prv_disconnected(void) {
  const uint8_t data[] = {0U, (uint8_t)HANDLE, (uint8_t)(HANDLE >> 8), 0x13U};

  prv_event(BLE_HCI_EVCODE_DISCONN_CMP, data, sizeof(data));
}

static int prv_send(uint8_t len, uint8_t fill) {
  uint8_t pkt[3U + 255U] = {(uint8_t)HANDLE, (uint8_t)(HANDLE >> 8), len};

  for (size_t i = 0U; i < len; i++) {
    pkt[3U + i] = (uint8_t)(fill + i);
  }

  return ble_transport_to_ll_sco(pkt, 3U + len);
}

static void prv_assert_packet(unsigned int at, uint8_t len, uint8_t status, uint8_t fill) {
  cl_assert(at < s_pkts);
  cl_assert_equal_i(s_pkt_len[at], 3U + len);
  cl_assert_equal_i(s_pkt[at][0], (uint8_t)HANDLE);
  cl_assert_equal_i(s_pkt[at][1], (uint8_t)(HANDLE >> 8) | (status << 4));
  cl_assert_equal_i(s_pkt[at][2], len);
  for (size_t i = 0U; i < len; i++) {
    cl_assert_equal_i(s_pkt[at][3U + i], (uint8_t)(fill + i));
  }
}

void test_nimble_sf32lb_sco__initialize(void) {
  memset(s_sram, 0xa5, sizeof(s_sram));
  s_region = (struct pbl_mem_region){.base = (uintptr_t)s_sram, .size = sizeof(s_sram)};
  s_sram_users = 0;
  s_pkts = 0U;
  nimble_hci__sf32lb_sco_init();
}

void test_nimble_sf32lb_sco__cleanup(void) {
  prv_disconnected();
  cl_assert_equal_i(s_sram_users, 0);
}

void test_nimble_sf32lb_sco__sets_the_rings_up(void) {
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->rd_idx, 0);
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->wr_idx, 0);
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->size, POOL_SIZE);
  cl_assert_equal_i(prv_ring(UPLINK_RING)->rd_idx, 0);
  cl_assert_equal_i(prv_ring(UPLINK_RING)->wr_idx, 0);
  cl_assert_equal_i(prv_ring(UPLINK_RING)->size, POOL_SIZE);
  cl_assert_equal_i(s_sram_users, 0);
}

void test_nimble_sf32lb_sco__nothing_without_a_connection(void) {
  prv_frame(60U, 0U, 1U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(prv_send(60U, 1U), BLE_ERR_UNK_CONN_ID);
}

void test_nimble_sf32lb_sco__hands_frames_over(void) {
  /* The controller codes narrowband speech: samples take twice the room */
  prv_connected(AIR_CVSD, 30U, 30U);
  cl_assert_equal_i(s_sram_users, 1);

  prv_frame(60U, 0U, 1U);
  prv_frame(60U, 2U, 9U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  cl_assert(nimble_hci__sf32lb_sco_poll());
  cl_assert(!nimble_hci__sf32lb_sco_poll());

  cl_assert_equal_i(s_pkts, 2);
  prv_assert_packet(0U, 60U, 0U, 1U);
  prv_assert_packet(1U, 60U, 2U, 9U);
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->rd_idx, prv_ring(DOWNLINK_RING)->wr_idx);
}

void test_nimble_sf32lb_sco__waits_for_a_whole_frame(void) {
  const uint8_t hdr[] = {60U, 0U, 0U, 0U};
  uint8_t data[60];

  for (size_t i = 0U; i < sizeof(data); i++) {
    data[i] = (uint8_t)(1U + i);
  }

  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  prv_write(hdr, 2U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  prv_write(&hdr[2], 2U);
  prv_write(data, 59U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->rd_idx, 0);
  prv_write(&data[59], 1U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  prv_assert_packet(0U, 60U, 0U, 1U);
}

void test_nimble_sf32lb_sco__frames_go_around_the_ring(void) {
  prv_connected(AIR_TRANSPARENT, 60U, 60U);

  for (unsigned int i = 0U; i < 40U; i++) {
    s_pkts = 0U;
    prv_frame(60U, i % 4U, (uint8_t)i);
    cl_assert(nimble_hci__sf32lb_sco_poll());
    prv_assert_packet(0U, 60U, i % 4U, (uint8_t)i);
    cl_assert(!nimble_hci__sf32lb_sco_poll());
  }
}

void test_nimble_sf32lb_sco__a_bad_header_starts_over(void) {
  prv_connected(AIR_TRANSPARENT, 60U, 60U);

  /* Not the length of the connection, then a status there is not */
  prv_frame(48U, 0U, 1U);
  prv_frame(60U, 0U, 2U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->rd_idx, prv_ring(DOWNLINK_RING)->wr_idx);

  prv_frame(60U, 4U, 3U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->rd_idx, prv_ring(DOWNLINK_RING)->wr_idx);

  prv_frame(60U, 0U, 4U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(s_pkts, 1);
  prv_assert_packet(0U, 60U, 0U, 4U);
}

void test_nimble_sf32lb_sco__indexes_out_of_the_pool_are_not_followed(void) {
  struct ring *ring = prv_ring(DOWNLINK_RING);
  uint32_t wr;

  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  prv_frame(60U, 0U, 1U);
  wr = ring->wr_idx;

  /* The index of the controller: nothing is read, and the index of the host stays */
  ring->wr_idx = PBL_FIELD_PREP(RING_IDX_MASK, POOL_SIZE);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(ring->rd_idx, 0);
  ring->wr_idx = UINT32_MAX;
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(ring->rd_idx, 0);

  /* The index of the host: it starts over from where the controller is */
  ring->wr_idx = wr;
  ring->rd_idx = PBL_FIELD_PREP(RING_IDX_MASK, 0xfff0U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(ring->rd_idx, wr);
  cl_assert_equal_i(s_pkts, 0);

  prv_frame(60U, 0U, 2U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  prv_assert_packet(0U, 60U, 0U, 2U);
}

void test_nimble_sf32lb_sco__pool_addresses_in_the_rings_are_not_followed(void) {
  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  prv_ring(DOWNLINK_RING)->rd_buf = 0x10U;
  prv_ring(DOWNLINK_RING)->wr_buf = 0x10U;
  prv_ring(UPLINK_RING)->rd_buf = 0x10U;
  prv_ring(UPLINK_RING)->wr_buf = 0x10U;

  prv_frame(60U, 0U, 1U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  prv_assert_packet(0U, 60U, 0U, 1U);

  cl_assert_equal_i(prv_send(60U, 7U), 0);
  cl_assert_equal_i(prv_pool(UPLINK_POOL)[0], 7);
  cl_assert_equal_i(prv_pool(UPLINK_POOL)[59], 66);
}

void test_nimble_sf32lb_sco__follows_a_change_of_length(void) {
  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  prv_frame(60U, 0U, 1U);
  cl_assert(nimble_hci__sf32lb_sco_poll());

  prv_changed(30U, 30U);
  for (unsigned int i = 0U; i < 3U; i++) {
    prv_frame(30U, 0U, (uint8_t)(10U + i));
    cl_assert(nimble_hci__sf32lb_sco_poll());
    prv_assert_packet(1U + i, 30U, 0U, (uint8_t)(10U + i));
  }
  cl_assert(!nimble_hci__sf32lb_sco_poll());

  /* A change for another connection, or one that failed, changes nothing */
  {
    uint8_t data[9] = {0U, 0x01U, 0x00U, 0U, 0U, 24U, 0U, 24U, 0U};

    prv_event(BLE_HCI_EVCODE_SYNCH_CONN_CHG, data, sizeof(data));
    data[0] = 0x0cU;
    data[1] = (uint8_t)HANDLE;
    prv_event(BLE_HCI_EVCODE_SYNCH_CONN_CHG, data, sizeof(data));
  }
  s_pkts = 0U;
  prv_frame(30U, 0U, 20U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  prv_assert_packet(0U, 30U, 0U, 20U);
}

void test_nimble_sf32lb_sco__a_change_keeps_the_room_samples_take(void) {
  prv_connected(AIR_CVSD, 30U, 30U);
  prv_changed(24U, 24U);
  prv_frame(48U, 0U, 1U);
  cl_assert(nimble_hci__sf32lb_sco_poll());
  prv_assert_packet(0U, 48U, 0U, 1U);
}

void test_nimble_sf32lb_sco__lengths_that_cannot_be_carried_stop_the_audio(void) {
  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  prv_changed(60U, 30U);
  cl_assert_equal_i(s_sram_users, 0);

  prv_frame(60U, 0U, 1U);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
  cl_assert_equal_i(prv_send(60U, 1U), BLE_ERR_UNK_CONN_ID);
}

void test_nimble_sf32lb_sco__connections_that_cannot_be_carried_have_no_audio(void) {
  static const struct {
    uint8_t air_mode;
    uint16_t rx_len;
    uint16_t tx_len;
  } connections[] = {
    {AIR_TRANSPARENT, 60U, 30U}, {AIR_TRANSPARENT, 0U, 0U},     {AIR_ALAW, 60U, 60U},
    {AIR_CVSD, 128U, 128U},      {AIR_TRANSPARENT, 256U, 256U},
  };

  for (size_t i = 0U; i < sizeof(connections) / sizeof(connections[0]); i++) {
    prv_connected(connections[i].air_mode, connections[i].rx_len, connections[i].tx_len);
    cl_assert_equal_i(s_sram_users, 0);
    cl_assert_equal_i(prv_send(60U, 1U), BLE_ERR_UNK_CONN_ID);
  }
}

void test_nimble_sf32lb_sco__sends_packets(void) {
  uint8_t data[60];

  prv_connected(AIR_TRANSPARENT, 60U, 60U);

  /* Around the ring */
  for (unsigned int i = 0U; i < 40U; i++) {
    cl_assert_equal_i(prv_send(60U, (uint8_t)i), 0);
    cl_assert_equal_i(prv_read(data, sizeof(data)), 60);
    for (size_t n = 0U; n < sizeof(data); n++) {
      cl_assert_equal_i(data[n], (uint8_t)(i + n));
    }
  }
}

void test_nimble_sf32lb_sco__does_not_send_more_than_the_controller_keeps_up_with(void) {
  uint8_t data[60];

  prv_connected(AIR_TRANSPARENT, 60U, 60U);

  cl_assert_equal_i(prv_send(60U, 1U), 0);
  cl_assert_equal_i(prv_send(60U, 2U), 0);
  cl_assert_equal_i(prv_send(60U, 3U), BLE_ERR_MEM_CAPACITY);
  cl_assert_equal_i(prv_send(60U, 4U), BLE_ERR_MEM_CAPACITY);

  /* The controller takes one: there is room for one more, which follows the second */
  cl_assert_equal_i(prv_read(data, sizeof(data)), 60);
  cl_assert_equal_i(data[0], 1);
  cl_assert_equal_i(prv_send(60U, 5U), 0);
  cl_assert_equal_i(prv_send(60U, 6U), BLE_ERR_MEM_CAPACITY);
  cl_assert_equal_i(prv_read(data, sizeof(data)), 60);
  cl_assert_equal_i(data[0], 2);
  cl_assert_equal_i(prv_read(data, sizeof(data)), 60);
  cl_assert_equal_i(data[0], 5);
  cl_assert_equal_i(prv_read(data, sizeof(data)), 0);
}

void test_nimble_sf32lb_sco__does_not_send_past_an_index_out_of_the_pool(void) {
  struct ring *ring = prv_ring(UPLINK_RING);

  prv_connected(AIR_TRANSPARENT, 60U, 60U);

  /* The index of the controller */
  ring->rd_idx = PBL_FIELD_PREP(RING_IDX_MASK, POOL_SIZE);
  cl_assert_equal_i(prv_send(60U, 1U), BLE_ERR_MEM_CAPACITY);
  cl_assert_equal_i(ring->wr_idx, 0);

  /* The index of the host: it starts over from where the controller is */
  ring->rd_idx = PBL_FIELD_PREP(RING_IDX_MASK, 100U);
  ring->wr_idx = PBL_FIELD_PREP(RING_IDX_MASK, 0x8000U);
  cl_assert_equal_i(prv_send(60U, 1U), 0);
  cl_assert_equal_i(ring->wr_idx, PBL_FIELD_PREP(RING_IDX_MASK, 160U));
  cl_assert_equal_i(prv_pool(UPLINK_POOL)[100], 1);
}

void test_nimble_sf32lb_sco__rejects_packets_that_are_not_whole(void) {
  const uint8_t pkt[] = {(uint8_t)HANDLE, (uint8_t)(HANDLE >> 8), 4U, 1U, 2U};

  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  cl_assert_equal_i(ble_transport_to_ll_sco(pkt, 2U), BLE_ERR_INV_HCI_CMD_PARMS);
  cl_assert_equal_i(ble_transport_to_ll_sco(pkt, sizeof(pkt)), BLE_ERR_INV_HCI_CMD_PARMS);
}

void test_nimble_sf32lb_sco__a_reset_of_the_controller_ends_the_audio(void) {
  const uint8_t data[] = {1U, 0x03U, 0x0cU, 0U};

  prv_connected(AIR_TRANSPARENT, 60U, 60U);
  prv_frame(60U, 0U, 1U);
  prv_event(BLE_HCI_EVCODE_COMMAND_COMPLETE, data, sizeof(data));

  cl_assert_equal_i(s_sram_users, 0);
  cl_assert_equal_i(prv_ring(DOWNLINK_RING)->wr_idx, 0);
  cl_assert(!nimble_hci__sf32lb_sco_poll());
}
