/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "buf.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/net/net.h>
#include <pbl/net/socket.h>

#define PBL_NET__MAC_LEN 6U

#define PBL_NET__ETHERTYPE_IPV4 0x0800U
#define PBL_NET__ETHERTYPE_ARP  0x0806U
#define PBL_NET__ETHERTYPE_IPV6 0x86DDU

#define PBL_NET__ETH_HDR_LEN     14U
#define PBL_NET__IPV4_HDR_LEN    20U
#define PBL_NET__IPV6_HDR_LEN    40U
#define PBL_NET__IP_PROTO_HOPOPT 0U
#define PBL_NET__IP_PROTO_ICMP   1U
#define PBL_NET__IP_PROTO_UDP    17U
#define PBL_NET__IP_PROTO_ICMPV6 58U
#define PBL_NET__UDP_HDR_LEN     8U

#define PBL_NET__IPV6_MIN_MTU  1280U
#define PBL_NET__IPV6_ADDR_LEN 16U

#define PBL_NET__MTU 1500U

// Room in front of an outgoing IP payload for the headers pushed in front of it: Ethernet and the
// largest IP header. Transport headers are part of the payload
#define PBL_NET__HEADROOM 64U

struct pbl_net__if;

struct pbl_net__if_ops {
  // Sends a frame; takes the buffer, sent or not. Returns 0 or a negative errno.
  int (*send)(struct pbl_net__if *nif, struct pbl_net__buf *b);
  // Lets the multicast frames to @p mcast through, besides unicast and broadcast ones.
  void (*set_filter)(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                     size_t num_mcast);
};

struct pbl_net__stats {
  uint32_t rx_dropped;
  uint32_t tx_dropped;
  uint32_t arp_conflicts;
  uint32_t dad_failures;
};

enum pbl_net__ipv6_addr_state {
  PBL_NET__IPV6_ADDR_FREE,
  // Being checked for duplicates: not used yet
  PBL_NET__IPV6_ADDR_TENTATIVE,
  PBL_NET__IPV6_ADDR_PREFERRED,
  // Past its preferred lifetime: kept for traffic already using it
  PBL_NET__IPV6_ADDR_DEPRECATED,
};

// An address of the interface, all with 64-bit prefixes and interface IDs of RFC 7217
struct pbl_net__ipv6_ifaddr {
  struct pbl_net_ipv6_addr addr;
  uint8_t state;
  uint8_t dad_counter;
  bool dad_sent;
  uint64_t dad_ms;
  // UINT64_MAX for ever
  uint64_t preferred_until_ms;
  uint64_t valid_until_ms;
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
  // The IPv4 address is a link-local one the stack took
  bool ipv4_ll;
  struct pbl_net_ipv4_addr ipv4_addr;
  struct pbl_net_ipv4_addr ipv4_mask;
  struct pbl_net_ipv4_addr ipv4_gw;
  // Link-local first, when there is one
  struct pbl_net__ipv6_ifaddr ipv6_addrs[CONFIG_NET_IPV6_ADDRS];
  uint8_t ipv6_hop_limit;
  uint16_t ipv6_mtu;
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

// Takes the stack's lock, under which all its state is: returns the interface, or NULL without
// taking it before the stack starts.
struct pbl_net__if *pbl_net__lock(void);
void pbl_net__unlock(void);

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
// Broadcasts a request for @p tpa from @p spa: a probe from 0.0.0.0, an announcement from @p tpa.
int pbl_net__arp_request(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *spa,
                         const struct pbl_net_ipv4_addr *tpa);

// IPv4 link-local addresses (RFC 3927), taken while no other address is set
void pbl_net__ipv4ll_reset(void);
void pbl_net__ipv4ll_start(struct pbl_net__if *nif);
// Gives the link-local address up, if it has one, and takes none until started again.
void pbl_net__ipv4ll_stop(struct pbl_net__if *nif);
void pbl_net__ipv4ll_link_up(struct pbl_net__if *nif);
// Checks a received ARP packet against the address probed or held. Returns true if it is
// consumed, as a conflict.
bool pbl_net__ipv4ll_arp_input(struct pbl_net__if *nif, bool request,
                               const uint8_t sha[PBL_NET__MAC_LEN],
                               const struct pbl_net_ipv4_addr *spa,
                               const struct pbl_net_ipv4_addr *tpa);
void pbl_net__ipv4ll_tick(struct pbl_net__if *nif);

// IPv4
struct pbl_net__ipv4_info {
  struct pbl_net_ipv4_addr src;
  struct pbl_net_ipv4_addr dst;
  uint8_t proto;
  bool to_us;
  // The packet from its header, for errors that quote it
  const uint8_t *pkt;
  size_t pkt_len;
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
// Answers the packet of @p ip with a destination unreachable error of @p code, if it may be.
void pbl_net__icmpv4_unreachable(struct pbl_net__if *nif, const struct pbl_net__ipv4_info *ip,
                                 uint8_t code);

#define PBL_NET__ICMP_UNREACH_PORT 3U

// IPv6
struct pbl_net__ipv6_info {
  struct pbl_net_ipv6_addr src;
  struct pbl_net_ipv6_addr dst;
  uint8_t hop_limit;
  // Sent to a group, not to one of our addresses
  bool mcast;
  bool router_alert;
  // The packet from its header, for errors that quote it
  const uint8_t *pkt;
  size_t pkt_len;
};

bool pbl_net__ipv6_is_unspecified(const struct pbl_net_ipv6_addr *a);
bool pbl_net__ipv6_is_mcast(const struct pbl_net_ipv6_addr *a);
bool pbl_net__ipv6_is_link_local(const struct pbl_net_ipv6_addr *a);
bool pbl_net__ipv6_eq(const struct pbl_net_ipv6_addr *a, const struct pbl_net_ipv6_addr *b);
void pbl_net__ipv6_solicited_node(const struct pbl_net_ipv6_addr *a, struct pbl_net_ipv6_addr *g);

// Clears the addresses and starts over with a new link-local one.
void pbl_net__ipv6_link_up(struct pbl_net__if *nif);
// Takes a tentative address, with lifetimes in seconds, UINT32_MAX for ever. Returns NULL when
// all slots are taken.
struct pbl_net__ipv6_ifaddr *pbl_net__ipv6_add_addr(struct pbl_net__if *nif,
                                                    const struct pbl_net_ipv6_addr *addr,
                                                    uint8_t dad_counter, uint32_t preferred_s,
                                                    uint32_t valid_s);
void pbl_net__ipv6_del_addr(struct pbl_net__if *nif, struct pbl_net__ipv6_ifaddr *ifa);
// One of our addresses, in any state.
struct pbl_net__ipv6_ifaddr *pbl_net__ipv6_find_addr(struct pbl_net__if *nif,
                                                     const struct pbl_net_ipv6_addr *addr);
// The link-local address once it is no longer tentative.
const struct pbl_net_ipv6_addr *pbl_net__ipv6_link_local(const struct pbl_net__if *nif);
// The address of @p prefix and interface ID derived for it: the same for the same prefix,
// interface and DAD counter, unknown off the device. Returns false for a reserved ID.
bool pbl_net__ipv6_make_addr(const struct pbl_net__if *nif, const uint8_t prefix[8],
                             uint8_t dad_counter, struct pbl_net_ipv6_addr *addr);
// Returns 0, or -EADDRNOTAVAIL without an address to reach @p dst from.
int pbl_net__ipv6_select_src(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst,
                             struct pbl_net_ipv6_addr *src);
// The checksum of an upper layer packet, with the pseudo-header.
uint16_t pbl_net__ipv6_cksum(const struct pbl_net_ipv6_addr *src,
                             const struct pbl_net_ipv6_addr *dst, uint8_t proto, const void *data,
                             size_t len);

void pbl_net__ipv6_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
// Sends @p b, the payload behind the header: @p proto is its first header. A @p hop_limit of 0
// takes the interface's. A @p next_hop is on the link, else the route to @p dst gives it.
int pbl_net__ipv6_output(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                         const struct pbl_net_ipv6_addr *src, const struct pbl_net_ipv6_addr *dst,
                         uint8_t hop_limit, const struct pbl_net_ipv6_addr *next_hop);

// ICMPv6
void pbl_net__icmpv6_reset(void);
void pbl_net__icmpv6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                           const struct pbl_net__ipv6_info *ip);
// Answers the packet of @p ip with a destination unreachable error of @p code, if it may be.
void pbl_net__icmpv6_unreachable(struct pbl_net__if *nif, const struct pbl_net__ipv6_info *ip,
                                 uint8_t code);

#define PBL_NET__ICMPV6_UNREACH_PORT 4U

// Neighbor discovery and address autoconfiguration
void pbl_net__nd_reset(void);
void pbl_net__nd_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                       const struct pbl_net__ipv6_info *ip);
// Returns 0, or -ENETUNREACH without a route.
int pbl_net__nd_next_hop(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst,
                         struct pbl_net_ipv6_addr *next_hop);
int pbl_net__nd_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                       const struct pbl_net_ipv6_addr *next_hop);
void pbl_net__nd_tick(struct pbl_net__if *nif);

// Echo requests of our own, one at a time
void pbl_net__ping_reset(void);
// Sends an echo request of @p len data bytes; @p done is called on its reply. Returns 0, -EBUSY
// while another awaits its reply, or a negative errno.
int pbl_net__ping_ipv4(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *dst, uint16_t seq,
                       size_t len, void (*done)(void));
int pbl_net__ping_ipv6(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst, uint16_t seq,
                       size_t len, void (*done)(void));
// Stops waiting for the reply.
void pbl_net__ping_end(void);
void pbl_net__ping_reply_ipv4(const struct pbl_net_ipv4_addr *src, uint16_t id, uint16_t seq);
void pbl_net__ping_reply_ipv6(const struct pbl_net_ipv6_addr *src, uint16_t id, uint16_t seq);

// Multicast listener discovery
void pbl_net__mld_reset(void);
void pbl_net__mld_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const struct pbl_net__ipv6_info *ip);
// Announces the group of @p addr, just joined.
void pbl_net__mld_join(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *addr);
void pbl_net__mld_tick(struct pbl_net__if *nif);

// UDP and its sockets
struct pbl_net__sock {
  bool used;
  bool connected;
  uint8_t family;
  // Bound once the port is set; the address may stay any
  struct pbl_net_sockaddr local;
  struct pbl_net_sockaddr peer;
  // Datagrams waiting, each a struct pbl_net__dgram then its payload, wrapping around
  uint8_t ring[CONFIG_NET_UDP_RX_BYTES];
  size_t ring_head;
  size_t ring_used;
  uint32_t rx_dropped;
};

struct pbl_net__dgram {
  struct pbl_net_sockaddr from;
  uint16_t len;
};

extern struct pbl_net__sock pbl_net__socks[CONFIG_NET_SOCKETS];

void pbl_net__udp_reset(void);
void pbl_net__udp4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip);
void pbl_net__udp6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv6_info *ip);
// Returns a free socket of @p family, or -EMFILE.
int pbl_net__udp_open(uint8_t family);
void pbl_net__udp_close(struct pbl_net__sock *sk);
// As pbl_net_bind(), a port of 0 picking one.
int pbl_net__udp_bind(struct pbl_net__if *nif, struct pbl_net__sock *sk,
                      const struct pbl_net_sockaddr *addr);
// As pbl_net_sendto(), @p to given.
int pbl_net__udp_send(struct pbl_net__if *nif, struct pbl_net__sock *sk, const void *data,
                      size_t len, const struct pbl_net_sockaddr *to);
// Takes the next datagram: its length, -EAGAIN without one, or -EMSGSIZE if it does not fit.
int pbl_net__udp_recv(struct pbl_net__sock *sk, void *buf, size_t len,
                      struct pbl_net_sockaddr *from);
// Datagrams are waiting for @p sk where none were, or the last message was missed. Provided by
// the socket layer.
void pbl_net__sock_ready(struct pbl_net__sock *sk);
// Whether the last message for @p sk could not be posted, its queue full.
bool pbl_net__sock_missed(const struct pbl_net__sock *sk);
