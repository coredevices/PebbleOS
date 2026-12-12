/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"
#include "net_private.h"

#include <string.h>

// The loopback interface: what is sent to an address of the stack waits here, and comes back in
// from the network thread, so that sending never runs the receive path under itself.

#define IPV6_HOP_LIMIT 64U

static struct pbl_net__buf *s_head;
static struct pbl_net__buf *s_tail;

static int prv_send(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  b->next = nullptr;
  if (s_tail != nullptr) {
    s_tail->next = b;
  } else {
    s_head = b;
  }
  s_tail = b;
  pbl_net__lo_kick();

  return 0;
}

static void prv_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                           size_t num_mcast) {
}

static const struct pbl_net__if_ops s_ops = {
  .send = prv_send,
  .set_filter = prv_set_filter,
};

struct pbl_net__if *pbl_net__lo_add(void) {
  static const uint8_t mac[PBL_NET__MAC_LEN];
  static const struct pbl_net_ipv4_addr addr = {{127, 0, 0, 1}};
  static const struct pbl_net_ipv4_addr mask = {{255, 0, 0, 0}};
  static const struct pbl_net_ipv6_addr addr6 = {{[15] = 1}};
  struct pbl_net__if *nif;
  struct pbl_net__ipv6_ifaddr *ifa;

  // Whatever waited went with the buffers
  s_head = nullptr;
  s_tail = nullptr;

  nif = pbl_net__if_add(&s_ops, nullptr, mac, PBL_NET__MTU);
  if (nif == nullptr) {
    return nullptr;
  }

  memcpy(nif->name, "lo", sizeof("lo"));
  nif->loopback = true;
  nif->link_up = true;
  nif->ipv4_set = true;
  nif->ipv4_addr = addr;
  nif->ipv4_mask = mask;
  nif->ipv6_hop_limit = IPV6_HOP_LIMIT;
  nif->ipv6_mtu = PBL_NET__MTU;
  ifa = pbl_net__ipv6_add_addr(nif, &addr6, 0U, UINT32_MAX, UINT32_MAX);
  if (ifa != nullptr) {
    ifa->state = PBL_NET__IPV6_ADDR_PREFERRED;
  }

  return nif;
}

void pbl_net__lo_poll(struct pbl_net__if *nif) {
  struct pbl_net__buf *b = s_head;

  // Those waiting now: what they have the stack send waits for the next turn
  s_head = nullptr;
  s_tail = nullptr;

  while (b != nullptr) {
    struct pbl_net__buf *next = b->next;

    b->next = nullptr;
    switch (b->len != 0U ? pbl_net__buf_data(b)[0] >> 4 : 0U) {
      case 4U:
        pbl_net__ipv4_input(nif, b);
        break;
      case 6U:
        pbl_net__ipv6_input(nif, b);
        break;
      default:
        pbl_net__buf_free(b);
        break;
    }
    b = next;
  }
}
