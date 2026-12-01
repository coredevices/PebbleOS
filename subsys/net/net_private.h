/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "buf.h"

#include <stdbool.h>
#include <stdint.h>

#include <pbl/net/net.h>

#define PBL_NET__MAC_LEN 6U

#define PBL_NET__ETHERTYPE_IPV4 0x0800U
#define PBL_NET__ETHERTYPE_ARP  0x0806U
#define PBL_NET__ETHERTYPE_IPV6 0x86DDU

#define PBL_NET__ETH_HDR_LEN   14U
#define PBL_NET__IPV4_HDR_LEN  20U
#define PBL_NET__IP_PROTO_ICMP 1U

#define PBL_NET__MTU 1500U

// Room in front of an outgoing IP payload for the headers pushed in front of it: Ethernet and the
// largest IP header. Transport headers are part of the payload
#define PBL_NET__HEADROOM 64U

struct pbl_net__if;

struct pbl_net__if_ops {
  // Sends a frame; takes the buffer, sent or not. Returns 0 or a negative errno.
  int (*send)(struct pbl_net__if *nif, struct pbl_net__buf *b);
};

struct pbl_net__stats {
  uint32_t rx_dropped;
  uint32_t tx_dropped;
  uint32_t arp_conflicts;
};

struct pbl_net__if {
  const struct pbl_net__if_ops *ops;
  void *ctx;
  uint8_t mac[PBL_NET__MAC_LEN];
  uint16_t mtu;
  // The controller inserts the checksums of IP packets without extension headers
  bool tx_csum;
  bool link_up;
  bool ipv4_set;
  struct pbl_net_ipv4_addr ipv4_addr;
  struct pbl_net_ipv4_addr ipv4_mask;
  struct pbl_net_ipv4_addr ipv4_gw;
  struct pbl_net__stats stats;
};

// Whether the controller inserts the checksums of @p b, an IP packet without extension headers,
// marked so: its checksum fields are then left zero.
static inline bool pbl_net__tx_csum(const struct pbl_net__if *nif, struct pbl_net__buf *b) {
  if (!nif->tx_csum) {
    return false;
  }

  b->flags |= PBL_NET__BUF_TX_CSUM;

  return true;
}

// Monotonic time of the stack, in milliseconds.
uint64_t pbl_net__now_ms(void);

// Sets up an interface, down, without addresses.
void pbl_net__if_init(struct pbl_net__if *nif, const struct pbl_net__if_ops *ops, void *ctx,
                      const uint8_t mac[PBL_NET__MAC_LEN], uint16_t mtu);

// Ethernet
void pbl_net__eth_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
int pbl_net__eth_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const uint8_t dst[PBL_NET__MAC_LEN], uint16_t type);

// ARP
void pbl_net__arp_reset(void);
void pbl_net__arp_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
int pbl_net__arp_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const struct pbl_net_ipv4_addr *next_hop);
void pbl_net__arp_tick(struct pbl_net__if *nif);

// IPv4
struct pbl_net__ipv4_info {
  struct pbl_net_ipv4_addr src;
  struct pbl_net_ipv4_addr dst;
  uint8_t proto;
  bool to_us;
};

void pbl_net__ipv4_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
int pbl_net__ipv4_output(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                         const struct pbl_net_ipv4_addr *dst);
bool pbl_net__ipv4_is_broadcast(const struct pbl_net__if *nif,
                                const struct pbl_net_ipv4_addr *addr);

// ICMPv4
void pbl_net__icmpv4_reset(void);
void pbl_net__icmpv4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                           const struct pbl_net__ipv4_info *ip);
