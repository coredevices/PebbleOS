/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "hci_alloc.h"

#include <pbl/kernel/assert.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>

// clang-format off
#include <os/os_mbuf.h>
// clang-format on
#include <nimble/transport.h>
#include <os/os_mempool.h>

PBL_LOG_MODULE_DECLARE(nimble, CONFIG_NIMBLE_LOG_LEVEL);

// Below the 2 s the host waits for a command, whose response may be behind the ACL data.
#define ACL_POOL_WAIT_MS 1000U
#define EVT_POOL_POLL_MS 5U

// Given when the host frees an ACL buffer of the controller's.
static PBL_SEM_DEFINE(s_acl_pool_avail, 0, 1);

// Kept out of the pool to receive the ACL data to drop. Never reaches the host.
static struct os_mbuf *s_acl_sink;

static struct os_mbuf *prv_alloc_acl(void) {
  // Set once a wait was in vain: no more waits until a buffer is free.
  static bool s_starved;
  uint64_t deadline = pbl_uptime_ms() + ACL_POOL_WAIT_MS;
  struct os_mbuf *om;

  while ((om = ble_transport_alloc_acl_from_ll()) == NULL) {
    uint64_t now = pbl_uptime_ms();

    if (s_starved || now >= deadline) {
      if (!s_starved) {
        PBL_LOG_WRN("No ACL buffers: dropping data");
        s_starved = true;
      }
      // Empty it of what it last received
      os_mbuf_adj(s_acl_sink, -(int)OS_MBUF_PKTLEN(s_acl_sink));
      return s_acl_sink;
    }

    // May be given for a buffer that the host's side of the pool then took.
    (void)pbl_sem_take(&s_acl_pool_avail, PBL_MSEC((uint32_t)(deadline - now)));
  }

  s_starved = false;

  return om;
}

static os_error_t prv_acl_put(struct os_mempool_ext *mpe, void *data, void *arg) {
  os_error_t err = os_memblock_put_from_cb(&mpe->mpe_mp, data);

  pbl_sem_give(&s_acl_pool_avail);

  return err;
}

static void *prv_alloc_evt(int discardable) {
  void *buf;

  // A discardable event without a buffer is dropped by the state machine.
  while ((buf = ble_transport_alloc_evt(discardable)) == NULL && !discardable) {
    pbl_thread_sleep(PBL_MSEC(EVT_POOL_POLL_MS));
  }

  return buf;
}

const struct hci_h4_allocators nimble_hci__allocs_from_ll = {
  .acl = prv_alloc_acl,
  .evt = prv_alloc_evt,
};

bool nimble_hci__alloc_is_sink(const struct os_mbuf *om) {
  return om == s_acl_sink;
}

void nimble_hci__alloc_init(void) {
  s_acl_sink = ble_transport_alloc_acl_from_ll();
  PBL_ASSERTN(s_acl_sink != NULL);

  ble_transport_register_put_acl_from_ll_cb(prv_acl_put);
}
