/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "hci_alloc.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/bt_hci.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/logging/logging.h>

// clang-format off
#include <os/os_mbuf.h>
// clang-format on
#include <nimble/hci_common.h>
#include <nimble/nimble_port_pbl.h>
#include <nimble/transport.h>
#include <nimble/transport/hci_h4.h>
#include <nimble/transport_impl.h>

PBL_LOG_MODULE_DECLARE(nimble, CONFIG_NIMBLE_LOG_LEVEL);

#define RX_RING_SIZE 2048U

static struct pbl_thread s_hci_thread;
PBL_THREAD_STACK_DEFINE(s_hci_task_stack, CONFIG_NIMBLE_HCI_THREAD_STACK_SIZE);
static PBL_SEM_DEFINE(s_rx_ready, 0, 1);
static PBL_SEM_DEFINE(s_open_done, 0, 1);
static PBL_MUTEX_DEFINE(s_open_lock);
static volatile int s_open_ret = -EAGAIN;
static struct hci_h4_sm s_hci_h4sm;

// Filled by the driver from its interrupt, drained by the HCI task
static uint8_t s_rx_ring[RX_RING_SIZE];
static volatile uint32_t s_rx_head;
static volatile uint32_t s_rx_tail;
// The driver holds back what did not fit, until resumed
static atomic_bool s_rx_stalled;
// An open asked of the HCI task
static atomic_bool s_open_pending;

static int prv_hci_frame_cb(uint8_t pkt_type, void *data) {
  switch (pkt_type) {
    case HCI_H4_EVT:
      return ble_transport_to_hs_evt(data);
    case HCI_H4_ACL:
      return nimble_hci__alloc_is_sink(data) ? 0 : ble_transport_to_hs_acl(data);
    default:
      pbl_panic();
  }

  return -1;
}

#ifdef CONFIG_NIMBLE_BLE_BREDR_SCO
// State of the H4 state machine between packets (HCI_H4_SM_W4_PKT_TYPE)
#define H4_SM_IDLE 0U

static uint8_t s_sco_pkt[BLE_HCI_SCO_HDR_SZ + UINT8_MAX];
static uint16_t s_sco_len;
static bool s_sco_rx;

// The H4 state machine knows no synchronous data, so it is picked out before it
static void prv_rx_byte(uint8_t byte) {
  if (!s_sco_rx) {
    if (s_hci_h4sm.state == H4_SM_IDLE && byte == PBL_BT_HCI_H4_SCO) {
      s_sco_rx = true;
      s_sco_len = 0U;
    } else if (hci_h4_sm_rx(&s_hci_h4sm, &byte, 1U) != 1) {
      PBL_LOG_ERR("hci_h4_sm_rx did not take a byte");
    }
    return;
  }

  s_sco_pkt[s_sco_len++] = byte;
  if (s_sco_len >= BLE_HCI_SCO_HDR_SZ && s_sco_len == BLE_HCI_SCO_HDR_SZ + s_sco_pkt[2]) {
    (void)ble_transport_to_hs_sco(s_sco_pkt, s_sco_len);
    s_sco_rx = false;
  }
}
#endif

static size_t prv_rx(const struct pbl_bt_hci *hci, const uint8_t *data, size_t len, void *arg) {
  size_t i;

  for (i = 0U; i < len; i++) {
    uint32_t head = s_rx_head;
    uint32_t next = (head + 1U) % RX_RING_SIZE;

    if (next == s_rx_tail) {
      atomic_store(&s_rx_stalled, true);
      break;
    }

    s_rx_ring[head] = data[i];
    s_rx_head = next;
  }

  pbl_sem_give(&s_rx_ready);

  return i;
}

// On the HCI task, so nothing is left of what a previous open received
static void prv_open(void) {
  int ret;

  s_rx_tail = s_rx_head;
  atomic_store(&s_rx_stalled, false);
  hci_h4_sm_init(&s_hci_h4sm, &nimble_hci__allocs_from_ll, prv_hci_frame_cb);
#ifdef CONFIG_NIMBLE_BLE_BREDR_SCO
  s_sco_rx = false;
#endif

  ret = pbl_bt_hci_open(BT_HCI, prv_rx, nullptr);
  if (ret != 0) {
    PBL_LOG_ERR("Bluetooth controller failed to open (%d)", ret);
  }
  s_open_ret = ret;
  pbl_sem_give(&s_open_done);
}

static void prv_hci_task_main(void *unused) {
  while (true) {
    pbl_sem_take(&s_rx_ready, PBL_FOREVER);

    if (atomic_exchange(&s_open_pending, false)) {
      prv_open();
      continue;
    }

    while (s_rx_tail != s_rx_head) {
      uint32_t tail = s_rx_tail;
      uint32_t head = s_rx_head;
      uint32_t len = (head > tail) ? (head - tail) : (RX_RING_SIZE - tail);

#ifdef CONFIG_NIMBLE_BLE_BREDR_SCO
      int consumed = 1;

      (void)len;
      prv_rx_byte(s_rx_ring[tail]);
#else
      int consumed = hci_h4_sm_rx(&s_hci_h4sm, &s_rx_ring[tail], len);
      if (consumed <= 0) {
        PBL_LOG_ERR("hci_h4_sm_rx returned %d", consumed);
        consumed = len;
      }
#endif
      s_rx_tail = (tail + consumed) % RX_RING_SIZE;
    }

    if (atomic_exchange(&s_rx_stalled, false)) {
      pbl_bt_hci_rx_resume(BT_HCI);
    }
  }
}

static int prv_send(uint8_t type, const void *data, size_t len, struct os_mbuf *om) {
  int ret, end_ret;

  // The first packet the host sends opens the controller
  ret = nimble_port_pbl_hci_open();
  if (ret != 0) {
    return ret;
  }

  ret = pbl_bt_hci_tx_begin(BT_HCI, type, len + ((om != nullptr) ? OS_MBUF_PKTLEN(om) : 0U));
  if (ret != 0) {
    return ret;
  }

  if (data != nullptr) {
    ret = pbl_bt_hci_tx_write(BT_HCI, data, len);
  }
  for (struct os_mbuf *x = om; x != NULL && ret == 0; x = SLIST_NEXT(x, om_next)) {
    ret = pbl_bt_hci_tx_write(BT_HCI, x->om_data, x->om_len);
  }
  end_ret = pbl_bt_hci_tx_end(BT_HCI);

  return (ret != 0) ? ret : end_ret;
}

void ble_transport_ll_init(void) {
  nimble_hci__alloc_init();

  struct pbl_thread_attr attr = {
    .name = "NimbleHCI",
    .entry = prv_hci_task_main,
    .prio = CONFIG_NIMBLE_HCI_THREAD_PRIO,
    .privileged = true,
    .stack = s_hci_task_stack,
    .stack_size = sizeof(s_hci_task_stack),
  };

  PBL_ASSERTN(pbl_thread_create(&s_hci_thread, &attr) == 0);
}

int ble_transport_to_ll_cmd_impl(void *buf) {
  struct ble_hci_cmd *cmd = buf;
  int ret;

  ret = prv_send(HCI_H4_CMD, buf, sizeof(*cmd) + cmd->length, nullptr);
  ble_transport_free(buf);

  return (ret == 0) ? 0 : BLE_ERR_HW_FAIL;
}

int ble_transport_to_ll_acl_impl(struct os_mbuf *om) {
  int ret = prv_send(HCI_H4_ACL, nullptr, 0U, om);

  os_mbuf_free_chain(om);

  return (ret == 0) ? 0 : BLE_ERR_HW_FAIL;
}

#ifdef CONFIG_NIMBLE_BLE_BREDR_SCO
int ble_transport_to_ll_sco_impl(const uint8_t *pkt, uint16_t len) {
  return (prv_send(PBL_BT_HCI_H4_SCO, pkt, len, nullptr) == 0) ? 0 : BLE_ERR_HW_FAIL;
}
#endif

int ble_transport_to_ll_iso_impl(struct os_mbuf *om) {
  int ret = prv_send(HCI_H4_ISO, nullptr, 0U, om);

  os_mbuf_free_chain(om);

  return (ret == 0) ? 0 : BLE_ERR_HW_FAIL;
}

int nimble_port_pbl_hci_open(void) {
  int ret;

  if (s_open_ret == 0) {
    return 0;
  }

  pbl_mutex_lock(&s_open_lock, PBL_FOREVER);
  if (s_open_ret != 0) {
    atomic_store(&s_open_pending, true);
    pbl_sem_give(&s_rx_ready);
    (void)pbl_sem_take(&s_open_done, PBL_FOREVER);
  }
  ret = s_open_ret;
  pbl_mutex_unlock(&s_open_lock);

  return ret;
}

int nimble_port_pbl_hci_close(void) {
  int ret = 0;

  pbl_mutex_lock(&s_open_lock, PBL_FOREVER);
  if (s_open_ret == 0) {
    s_open_ret = -EAGAIN;
    ret = pbl_bt_hci_close(BT_HCI);
    if (ret != 0) {
      PBL_LOG_ERR("Bluetooth controller failed to close (%d)", ret);
    }
  }
  pbl_mutex_unlock(&s_open_lock);

  return ret;
}

struct pbl_thread *nimble_port_pbl_hci_thread(void) {
  return &s_hci_thread;
}
