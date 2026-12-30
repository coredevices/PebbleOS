/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sf32lb_priv.h"

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/remoteproc/sf32lb.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#ifdef CONFIG_SOCINFO
#include <pbl/drivers/socinfo.h>
#endif

PBL_LOG_MODULE_DEFINE(driver_bt_hci_sf32lb, CONFIG_DRIVER_BT_HCI_LOG_LEVEL);

#define TX_TIMEOUT_MS 100U

#define H4_EVT_HDR_LEN 2U
#define H4_ACL_HDR_LEN 4U
#define ISO_LEN_MASK   0x3fffU

#define EVT_CMD_COMPLETE 0x0eU
// Vendor event the controller sends once up, which the host would take for an answer
#define OP_BLE_READY 0xfc11U

// Controller NVDS, read by the LCPU ROM on boot, in its SRAM region
#ifdef CONFIG_SOC_SF32LB57
#define NVDS_OFFSET 0x13600U
#else
#define NVDS_OFFSET 0xfe00U
#endif
#define NVDS_MAGIC   0x4e564453UL
#define NVDS_HDR_LEN 8U

#define NVDS_TAG_BD_ADDR     0x01U
#define NVDS_TAG_WAKEUP_TIME 0x0dU
#define NVDS_BD_ADDR_LEN     6U

#define NVDS_WAKEUP_TIME_US 4500U

// Maximum sleep duration (10 s), controller logs off, scheduling
static const uint8_t s_nvds_defaults[] = {0x12U, 0x01U, 0x01U, 0x2fU, 0x04U, 0x20U,
                                          0x00U, 0x00U, 0x00U, 0x15U, 0x01U, 0x01U};

// The eFUSE unique ID starts with the identity address, its checksum and a magic byte
#define UID_SIZE  16U
#define UID_MAGIC 0xa5U

#define RING_POOL_SIZE(region_size) (((region_size) - sizeof(struct ring)) & ~3U)

// LCPU to HCPU ring, in the LCPU SRAM region
#ifdef CONFIG_SOC_SF32LB57
#define RX_RING_OFFSET 0x13a00U
#else
#define RX_RING_OFFSET 0x2800U
#endif
#define RX_RING_SIZE      512U
#define RX_RING_POOL_SIZE RING_POOL_SIZE(RX_RING_SIZE)

static const struct pbl_bt_hci_sf32lb *prv_get(const struct pbl_bt_hci *hci) {
  return PBL_CONTAINER_OF(hci, const struct pbl_bt_hci_sf32lb, hci);
}

static volatile struct ring *prv_tx(const struct pbl_bt_hci_sf32lb *sf) {
  return (volatile struct ring *)pbl_rproc_sf32lb_get_ipc_mem(sf->lcpu)->base;
}

static volatile struct ring *prv_rx(const struct pbl_bt_hci_sf32lb *sf) {
  return (volatile struct ring *)(pbl_rproc_sf32lb_get_sram(sf->lcpu)->base + RX_RING_OFFSET);
}

// The pools follow the rings: the addresses the LCPU writes in them are not followed
static uint8_t *prv_tx_pool(const struct pbl_bt_hci_sf32lb *sf) {
  return (uint8_t *)(pbl_rproc_sf32lb_get_ipc_mem(sf->lcpu)->base + sizeof(struct ring));
}

static const uint8_t *prv_rx_pool(const struct pbl_bt_hci_sf32lb *sf) {
  return (const uint8_t *)(pbl_rproc_sf32lb_get_sram(sf->lcpu)->base + RX_RING_OFFSET +
                           sizeof(struct ring));
}

static void prv_ring_reset_tx(const struct pbl_bt_hci_sf32lb *sf) {
  const struct pbl_mem_region *mem = pbl_rproc_sf32lb_get_ipc_mem(sf->lcpu);
  volatile struct ring *tx = prv_tx(sf);

  tx->rd_idx = 0U;
  tx->wr_idx = 0U;
  tx->wr_buf = (uint32_t)(uintptr_t)prv_tx_pool(sf);
  tx->rd_buf = pbl_rproc_sf32lb_da(sf->lcpu, (uintptr_t)prv_tx_pool(sf));
  tx->size = (int16_t)RING_POOL_SIZE(mem->size);
  pbl_wmb();
}

static void prv_ring_put(const struct pbl_bt_hci_sf32lb *sf, const uint8_t *data, size_t len) {
  volatile struct ring *ring = prv_tx(sf);
  uint32_t size = (uint32_t)ring->size;
  uint32_t wr = ring->wr_idx;
  uint32_t idx = PBL_FIELD_GET(RING_IDX_MASK, wr);
  uint8_t *pool = prv_tx_pool(sf);
  size_t first;

  pbl_mb();

  first = PBL_MIN(len, size - idx);
  memcpy(&pool[idx], data, first);
  memcpy(pool, &data[first], len - first);

  pbl_wmb();
  ring->wr_idx = ring_advance(wr, len, size);
}

// Contiguous data from the LCPU, in place. The LCPU may sleep once there is none, so its RAM
// is not touched then.
static size_t prv_ring_peek(const struct pbl_bt_hci_sf32lb *sf, const uint8_t **data) {
  volatile struct ring *rx = prv_rx(sf);
  uint32_t wr, rd, size, idx, used;

  if (sf->state->rx_pending == 0U) {
    return 0U;
  }

  wr = rx->wr_idx;
  rd = rx->rd_idx;
  size = (uint32_t)rx->size;
  idx = PBL_FIELD_GET(RING_IDX_MASK, rd);

  if (size == 0U || size > RX_RING_POOL_SIZE || idx >= size) {
    return 0U;
  }

  used = ring_used(rd, wr, size);
  if (used == 0U) {
    return 0U;
  }

  pbl_rmb();
  *data = prv_rx_pool(sf) + idx;

  return PBL_MIN(used, size - idx);
}

static void prv_ring_consume(const struct pbl_bt_hci_sf32lb *sf, size_t len) {
  volatile struct ring *rx = prv_rx(sf);
  uint32_t size = (uint32_t)rx->size;

  pbl_mb();

  sf->state->rx_pending = ring_used(rx->rd_idx, rx->wr_idx, size) - len;
  rx->rd_idx = ring_advance(rx->rd_idx, len, size);
}

static void prv_set_busy(struct pbl_bt_hci_sf32lb_state *state, bool busy) {
  if (state->busy == busy) {
    return;
  }

  state->busy = busy;
  if (busy) {
    pbl_idle_state_block(SOC_SF32LB_IDLE_WFI);
  } else {
    pbl_idle_state_release(SOC_SF32LB_IDLE_WFI);
  }
}

// A whole event, held in pkt: true if it is handed over
static bool prv_event(const struct pbl_bt_hci_sf32lb *sf, const uint8_t *pkt) {
  const uint8_t code = pkt[1];
  const uint8_t len = pkt[2];
  const uint8_t *params = &pkt[3];

  if (code == EVT_CMD_COMPLETE && len >= 3U && pbl_get_le16(&params[1]) == OP_BLE_READY) {
    return false;
  }

#ifdef CONFIG_BT_HCI_SF32LB_SCO
  pbl_bt_hci_sf32lb__sco_event(sf, code, params, len);
#endif

  return true;
}

// Takes the bytes of a packet header from data, returning how many
static size_t prv_header(const struct pbl_bt_hci_sf32lb *sf, const uint8_t *data, size_t len) {
  struct pbl_bt_hci_sf32lb_state *state = sf->state;
  size_t take;

  if (state->pkt_len == 0U) {
    switch (data[0]) {
      case PBL_BT_HCI_H4_EVT:
        state->pkt_need = 1U + H4_EVT_HDR_LEN;
        break;
      case PBL_BT_HCI_H4_ACL:
      case PBL_BT_HCI_H4_ISO:
        state->pkt_need = 1U + H4_ACL_HDR_LEN;
        break;
      default:
        PBL_LOG_ERR("Unknown packet type %u", data[0]);
        return 1U;
    }
  }

  take = PBL_MIN(len, (size_t)(state->pkt_need - state->pkt_len));
  memcpy(&state->pkt[state->pkt_len], data, take);
  state->pkt_len += take;

  if (state->pkt_len < state->pkt_need) {
    return take;
  }

  switch (state->pkt[0]) {
    case PBL_BT_HCI_H4_EVT:
      if (state->pkt_need == 1U + H4_EVT_HDR_LEN && state->pkt[2] != 0U) {
        state->pkt_need += state->pkt[2];
        break;
      }
      if (prv_event(sf, state->pkt)) {
        state->pkt_done = true;
      } else {
        state->pkt_len = 0U;
      }
      break;
    case PBL_BT_HCI_H4_ACL:
      state->pass = pbl_get_le16(&state->pkt[3]);
      state->pkt_done = true;
      break;
    default:
      state->pass = pbl_get_le16(&state->pkt[3]) & ISO_LEN_MASK;
      state->pkt_done = true;
      break;
  }

  return take;
}

// Hands over what the controller has, until the host takes no more. Called with interrupts
// locked.
static void prv_rx_process(const struct pbl_bt_hci_sf32lb *sf) {
  struct pbl_bt_hci_sf32lb_state *state = sf->state;
  const uint8_t *data;
  size_t len, n;

  while (true) {
    if (state->pkt_done) {
      n = pbl_bt_hci_rx(&sf->hci, &state->pkt[state->pkt_out], state->pkt_len - state->pkt_out);
      state->pkt_out += n;
      if (state->pkt_out < state->pkt_len) {
        return;
      }
      state->pkt_done = false;
      state->pkt_len = 0U;
      state->pkt_out = 0U;
    }

    len = prv_ring_peek(sf, &data);

    if (state->pass > 0U) {
      if (len == 0U) {
        return;
      }
      len = PBL_MIN(len, (size_t)state->pass);
      n = pbl_bt_hci_rx(&sf->hci, data, len);
      prv_ring_consume(sf, n);
      state->pass -= n;
      if (n < len) {
        return;
      }
      continue;
    }

    if (len > 0U) {
      prv_ring_consume(sf, prv_header(sf, data, len));
      continue;
    }

#ifdef CONFIG_BT_HCI_SF32LB_SCO
    // Audio goes between packets, once there is no event to hand over
    if (state->pkt_len == 0U) {
      state->pkt_len = pbl_bt_hci_sf32lb__sco_receive(sf, state->pkt);
      if (state->pkt_len > 0U) {
        state->pkt_done = true;
        continue;
      }
    }
#endif

    return;
  }
}

static void prv_mbox_rx(const struct pbl_mbox_client *cl, const void *msg) {
  struct pbl_bt_hci_sf32lb_state *state = PBL_CONTAINER_OF(cl, struct pbl_bt_hci_sf32lb_state, cl);
  const struct pbl_bt_hci_sf32lb *sf = state->sf;
  volatile struct ring *rx = prv_rx(sf);

  pbl_irq_lock();
  state->rx_pending = ring_used(rx->rd_idx, rx->wr_idx, (uint32_t)rx->size);
  prv_rx_process(sf);
  pbl_irq_unlock();
}

static void prv_mbox_tx_done(const struct pbl_mbox_client *cl, const void *msg, int ret) {
  struct pbl_bt_hci_sf32lb_state *state = PBL_CONTAINER_OF(cl, struct pbl_bt_hci_sf32lb_state, cl);
  const struct pbl_bt_hci_sf32lb *sf = state->sf;
  volatile struct ring *tx = prv_tx(sf);
  bool drained;

  pbl_irq_lock();
  drained = ring_used(tx->rd_idx, tx->wr_idx, (uint32_t)tx->size) == 0U;
  if (!drained && ret == 0) {
    // The LCPU took the doorbell before draining the ring
    ret = pbl_mbox_send(pbl_rproc_sf32lb_get_tx_chan(sf->lcpu), nullptr);
  }
  // With no doorbell under way, nothing else would let the system sleep again
  if (drained || ret != 0) {
    prv_set_busy(state, false);
  }
  pbl_irq_unlock();

  if (ret != 0) {
    PBL_LOG_ERR("TX doorbell failed (%d)", ret);
  }
}

#ifdef CONFIG_BT_HCI_SF32LB_SCO
static void prv_mbox_audio(const struct pbl_mbox_client *cl, const void *msg) {
  struct pbl_bt_hci_sf32lb_state *state =
      PBL_CONTAINER_OF(cl, struct pbl_bt_hci_sf32lb_state, audio_cl);

  pbl_irq_lock();
  prv_rx_process(state->sf);
  pbl_irq_unlock();
}
#endif

// The identity address, if the part has one
static bool prv_bd_addr(uint8_t *addr) {
#ifdef CONFIG_SOCINFO
  uint8_t uid[UID_SIZE];
  uint8_t chksum = 0U;

  if (pbl_socinfo_get_unique_id_size(SOCINFO) != sizeof(uid) ||
      pbl_socinfo_get_unique_id(SOCINFO, uid, sizeof(uid)) != 0 || uid[7] != UID_MAGIC) {
    return false;
  }

  for (size_t i = 0U; i < NVDS_BD_ADDR_LEN; i++) {
    chksum += uid[i];
  }
  if (chksum != uid[6]) {
    PBL_LOG_ERR("The identity address in the eFUSE is corrupt");
    return false;
  }

  memcpy(addr, uid, NVDS_BD_ADDR_LEN);

  return true;
#else
  return false;
#endif
}

// The ROM default address is shared by every part: with none of its own, the controller is left
// without one, and the host takes a random static address.
static void prv_nvds_config(const struct pbl_bt_hci_sf32lb *sf) {
  uint8_t *nvds = (uint8_t *)(pbl_rproc_sf32lb_get_sram(sf->lcpu)->base + NVDS_OFFSET);
  uint8_t *p = nvds + NVDS_HDR_LEN;
  uint8_t addr[NVDS_BD_ADDR_LEN];

  if (prv_bd_addr(addr)) {
    *p++ = NVDS_TAG_BD_ADDR;
    *p++ = NVDS_BD_ADDR_LEN;
    memcpy(p, addr, NVDS_BD_ADDR_LEN);
    p += NVDS_BD_ADDR_LEN;
  }

  *p++ = NVDS_TAG_WAKEUP_TIME;
  *p++ = 2U;
  *p++ = (uint8_t)NVDS_WAKEUP_TIME_US;
  *p++ = (uint8_t)(NVDS_WAKEUP_TIME_US >> 8);

  memcpy(p, s_nvds_defaults, sizeof(s_nvds_defaults));
  p += sizeof(s_nvds_defaults);

  *(volatile uint32_t *)nvds = NVDS_MAGIC;
  *(volatile uint16_t *)(nvds + 4) = (uint16_t)(p - (nvds + NVDS_HDR_LEN));
  *(volatile uint16_t *)(nvds + 6) = 0U;
}

static void prv_mbox_free(const struct pbl_bt_hci_sf32lb *sf) {
  pbl_mbox_free(pbl_rproc_sf32lb_get_rx_chan(sf->lcpu));
  pbl_mbox_free(pbl_rproc_sf32lb_get_tx_chan(sf->lcpu));
#ifdef CONFIG_BT_HCI_SF32LB_SCO
  pbl_mbox_free(pbl_rproc_sf32lb_get_audio_rx_chan(sf->lcpu));
  pbl_mbox_free(pbl_rproc_sf32lb_get_audio_tx_chan(sf->lcpu));
#endif
}

static int prv_mbox_request(const struct pbl_bt_hci_sf32lb *sf) {
  struct pbl_bt_hci_sf32lb_state *state = sf->state;
  int ret;

  ret = pbl_mbox_request(pbl_rproc_sf32lb_get_rx_chan(sf->lcpu), &state->cl);
  if (ret == 0) {
    ret = pbl_mbox_request(pbl_rproc_sf32lb_get_tx_chan(sf->lcpu), &state->cl);
  }
#ifdef CONFIG_BT_HCI_SF32LB_SCO
  // The LCPU rings for each audio packet it received or sent
  if (ret == 0) {
    ret = pbl_mbox_request(pbl_rproc_sf32lb_get_audio_rx_chan(sf->lcpu), &state->audio_cl);
  }
  if (ret == 0) {
    ret = pbl_mbox_request(pbl_rproc_sf32lb_get_audio_tx_chan(sf->lcpu), &state->audio_cl);
  }
#endif
  if (ret != 0) {
    prv_mbox_free(sf);
  }

  return ret;
}

// Booting the LCPU calibrates the radio for about a second
static int prv_open(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_sf32lb *sf = prv_get(hci);
  struct pbl_bt_hci_sf32lb_state *state = sf->state;
  int ret;

  // The mailbox is reached through LPSYS, which stays awake until the LCPU runs
  pbl_rproc_sf32lb_sram_get(sf->lcpu);

  // Each open boots the controller afresh
  if (state->idle) {
    pbl_rproc_shutdown(sf->lcpu);
    state->idle = false;
  }

  state->pkt_len = 0U;
  state->pkt_out = 0U;
  state->pkt_done = false;
  state->pass = 0U;
  state->rx_pending = 0U;

  prv_ring_reset_tx(sf);

  ret = prv_mbox_request(sf);
  if (ret != 0) {
    pbl_rproc_sf32lb_sram_put(sf->lcpu);
    return ret;
  }

  prv_nvds_config(sf);

  ret = pbl_rproc_boot(sf->lcpu);
  pbl_rproc_sf32lb_sram_put(sf->lcpu);
  if (ret != 0) {
    prv_mbox_free(sf);
    return ret;
  }

#ifdef CONFIG_BT_HCI_SF32LB_SCO
  pbl_irq_lock();
  pbl_bt_hci_sf32lb__sco_start(sf);
  pbl_irq_unlock();
#endif

  return 0;
}

// The LCPU is left running: idle, it sleeps far deeper than LPSYS parked after it ran
static int prv_close(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_sf32lb *sf = prv_get(hci);
  bool idle = true;

  prv_mbox_free(sf);

  // Nothing received changes the call from here on
  pbl_irq_lock();
  sf->state->rx_pending = 0U;
#ifdef CONFIG_BT_HCI_SF32LB_SCO
  // With a call up it would not idle, and the audio rings are reset below
  idle = !sf->state->sco.active;
#endif
  pbl_irq_unlock();

  if (!idle) {
    pbl_rproc_shutdown(sf->lcpu);
  }
  sf->state->idle = idle;

  pbl_irq_lock();
#ifdef CONFIG_BT_HCI_SF32LB_SCO
  pbl_bt_hci_sf32lb__sco_event(sf, 0x10U, nullptr, 0U);
#endif
  prv_set_busy(sf->state, false);
  pbl_irq_unlock();

  return 0;
}

static void prv_rx_resume(const struct pbl_bt_hci *hci) {
  pbl_irq_lock();
  prv_rx_process(prv_get(hci));
  pbl_irq_unlock();
}

// Nothing of a packet is written until all of it fits: one that times out half written would
// leave the controller out of frame for good.
static int prv_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len) {
  const struct pbl_bt_hci_sf32lb *sf = prv_get(hci);
  struct pbl_bt_hci_sf32lb_state *state = sf->state;
  volatile struct ring *tx = prv_tx(sf);
  uint32_t size = (uint32_t)tx->size;
  uint64_t start = pbl_uptime_ms();

  state->tx_type = type;

  if (type == PBL_BT_HCI_H4_SCO) {
#ifdef CONFIG_BT_HCI_SF32LB_SCO
    if (len > sizeof(state->sco_tx)) {
      return -EMSGSIZE;
    }
    state->sco_tx_len = 0U;
    state->tx_left = (uint16_t)len;
    return 0;
#else
    return -ENOTSUP;
#endif
  }

  if (1U + len > size) {
    return -EMSGSIZE;
  }

  while (size - ring_used(tx->rd_idx, tx->wr_idx, size) < 1U + len) {
    if (pbl_uptime_ms() - start >= TX_TIMEOUT_MS) {
      return -ETIMEDOUT;
    }

    pbl_sleep_ms(1U);
  }

  prv_ring_put(sf, &type, 1U);
  state->tx_left = (uint16_t)len;

  return 0;
}

static int prv_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len) {
  const struct pbl_bt_hci_sf32lb *sf = prv_get(hci);
  struct pbl_bt_hci_sf32lb_state *state = sf->state;

  if (len > state->tx_left) {
    return -EINVAL;
  }
  state->tx_left -= len;

#ifdef CONFIG_BT_HCI_SF32LB_SCO
  if (state->tx_type == PBL_BT_HCI_H4_SCO) {
    memcpy(&state->sco_tx[state->sco_tx_len], data, len);
    state->sco_tx_len += len;
    return 0;
  }
#endif

  prv_ring_put(sf, data, len);

  return 0;
}

static int prv_tx_end(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_sf32lb *sf = prv_get(hci);
  struct pbl_bt_hci_sf32lb_state *state = sf->state;
  int ret = 0;
  int err;

#ifdef CONFIG_BT_HCI_SF32LB_SCO
  if (state->tx_type == PBL_BT_HCI_H4_SCO) {
    pbl_irq_lock();
    ret = pbl_bt_hci_sf32lb__sco_send(sf, state->sco_tx, state->sco_tx_len);
    pbl_irq_unlock();
    return ret;
  }
#endif

  // A packet left short would leave the controller out of frame: pad it
  while (state->tx_left > 0U) {
    static const uint8_t zero;

    prv_ring_put(sf, &zero, 1U);
    state->tx_left--;
    ret = -EIO;
  }

  pbl_irq_lock();
  prv_set_busy(state, true);
  err = pbl_mbox_send(pbl_rproc_sf32lb_get_tx_chan(sf->lcpu), nullptr);
  if (err != 0) {
    prv_set_busy(state, false);
  }
  pbl_irq_unlock();

  if (err != 0) {
    PBL_LOG_ERR("TX doorbell failed (%d)", err);
    if (ret == 0) {
      ret = err;
    }
  }

  return ret;
}

const struct pbl_bt_hci_ops pbl_bt_hci_sf32lb_ops = {
  .open = prv_open,
  .close = prv_close,
  .tx_begin = prv_tx_begin,
  .tx_write = prv_tx_write,
  .tx_end = prv_tx_end,
  .rx_resume = prv_rx_resume,
};

int pbl_bt_hci_sf32lb_init(const struct pbl_device *dev) {
  const struct pbl_bt_hci_sf32lb *sf =
      PBL_CONTAINER_OF(dev, const struct pbl_bt_hci_sf32lb, hci.dev);
  struct pbl_bt_hci_sf32lb_state *state = sf->state;

  // The getters above take the SF32LB driver's
  if (sf->lcpu->ops != &pbl_rproc_sf32lb_ops) {
    return -EINVAL;
  }

  state->sf = sf;
  state->cl = (struct pbl_mbox_client){
    .rx_callback = prv_mbox_rx,
    .tx_done = prv_mbox_tx_done,
  };
#ifdef CONFIG_BT_HCI_SF32LB_SCO
  state->audio_cl = (struct pbl_mbox_client){
    .rx_callback = prv_mbox_audio,
  };
#endif

  return 0;
}

#include PBL_DT_INSTANCES(sifli_sf32lb52_lcpu_bt_hci)
