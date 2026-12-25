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
#define PBL_NET__IP_PROTO_IGMP   2U
#define PBL_NET__IP_PROTO_TCP    6U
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
  // Sends a frame, or an IP packet on an interface without a link layer; takes the buffer, sent or
  // not. Returns 0 or a negative errno.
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
  uint32_t pmtu_updates;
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

enum pbl_net__dns_source {
  PBL_NET__DNS_NONE,
  PBL_NET__DNS_STATIC,
  PBL_NET__DNS_DHCP,
  PBL_NET__DNS_RDNSS,
};

// A DNS server, where it came from, until when
struct pbl_net__dns_server {
  struct pbl_net_sockaddr addr;
  uint8_t source;
  // UINT64_MAX for ever
  uint64_t until_ms;
};

// A neighbor found with ARP, or being looked for
struct pbl_net__arp_entry {
  uint8_t state;
  uint8_t requests;
  struct pbl_net_ipv4_addr ip;
  uint8_t mac[PBL_NET__MAC_LEN];
  uint64_t time_ms;
  struct pbl_net__buf *pending;
};

// A neighbor found with neighbor discovery, or being looked for
struct pbl_net__nbr {
  uint8_t state;
  uint8_t probes;
  struct pbl_net_ipv6_addr ip;
  uint8_t mac[PBL_NET__MAC_LEN];
  uint64_t time_ms;
  struct pbl_net__buf *pending;
};

struct pbl_net__router {
  bool used;
  struct pbl_net_ipv6_addr ip;
  uint64_t until_ms;
};

struct pbl_net__prefix {
  bool used;
  uint8_t len;
  struct pbl_net_ipv6_addr prefix;
  uint64_t until_ms;
};

// The IPv4 link-local address taken or being checked
struct pbl_net__ipv4ll {
  uint8_t state;
  uint8_t sent;
  uint8_t conflicts;
  struct pbl_net_ipv4_addr addr;
  uint64_t next_ms;
  // 0 before the first defense
  uint64_t defended_ms;
};

// What a message from a server says, checked
struct pbl_net__dhcp_offer {
  uint8_t type;
  struct pbl_net_ipv4_addr yiaddr;
  struct pbl_net_ipv4_addr server;
  struct pbl_net_ipv4_addr mask;
  struct pbl_net_ipv4_addr router;
  struct pbl_net_sockaddr dns[2];
  uint8_t num_dns;
  uint32_t lease_s;
  uint32_t t1_s;
  uint32_t t2_s;
  bool has_server;
  bool has_mask;
  bool has_router;
};

struct pbl_net__dhcp {
  uint8_t state;
  uint32_t xid;
  uint8_t tries;
  uint32_t backoff_s;
  uint64_t started_ms;
  // The next send, probe or step: 0 for none
  uint64_t next_ms;
  struct pbl_net__dhcp_offer lease;
  uint8_t probes;
  uint8_t announces;
  uint64_t announce_ms;
  // When the last request went: the lease runs from then (RFC 2131 4.4.1)
  uint64_t requested_ms;
  uint64_t t1_ms;
  uint64_t t2_ms;
  uint64_t expire_ms;
  // When link-local starts while no lease comes, 0 once it did
  uint64_t link_local_ms;
  bool conflict;
};

// A group sockets joined, as many times as @c refs
struct pbl_net__group {
  uint8_t family;
  uint8_t refs;
  // The unsolicited report goes again on the next tick
  bool repeat;
  union {
    struct pbl_net_ipv4_addr ipv4;
    struct pbl_net_ipv6_addr ipv6;
  };
};

struct pbl_net__if {
  // From 1 on, as sockets and the API name the interface: 0 while it is free
  uint8_t index;
  char name[PBL_NET_IF_NAME_LEN];
  // Among the interfaces with a gateway or a router, the lowest wins
  uint16_t metric;
  // What changed, a set of enum pbl_net_event, until the subscribers are told
  uint8_t events;
  const struct pbl_net__if_ops *ops;
  void *ctx;
  uint8_t mac[PBL_NET__MAC_LEN];
  uint16_t mtu;
  // The controller inserts the checksums of IP packets without extension headers
  bool tx_csum;
  // The loopback interface: no link layer nor neighbors, and every address of the stack is its
  bool loopback;
  // A link to one peer: no link layer header nor neighbors, every packet goes to it as it is
  bool p2p;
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
  // Those learnt on the link: from DHCP first, then from router advertisements
  struct pbl_net__dns_server dns[CONFIG_NET_DNS_SERVERS];
  struct pbl_net__group groups[CONFIG_NET_MCAST_GROUPS];
  struct pbl_net__stats stats;
  struct pbl_net__arp_entry arp[CONFIG_NET_ARP_ENTRIES];
  struct pbl_net__nbr nbrs[CONFIG_NET_IPV6_NEIGHBORS];
  struct pbl_net__router routers[CONFIG_NET_IPV6_ROUTERS];
  struct pbl_net__prefix prefixes[CONFIG_NET_IPV6_PREFIXES];
  // Router solicitations sent, the last one when, until an advertisement comes
  uint8_t rs_count;
  uint64_t rs_ms;
  bool ra_seen;
  // MLD queries are answered on the next tick, at most once a second however many come
  bool mld_report_due;
  // IGMP queries too; IGMPv2 is spoken until then, while a router of that version is heard
  bool igmp_report_due;
  uint64_t igmp_v2_until;
  // To report the groups anew when an address is taken, or the link comes
  bool igmp_had_addr;
  struct pbl_net__ipv4ll ll;
  struct pbl_net__dhcp dhcp;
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

// Path MTUs

void pbl_net__pmtu_reset(void);
// The MTU of the path to @p dst, the port ignored: the link's unless a router told less.
uint16_t pbl_net__pmtu(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *dst);
// A router could not forward a packet to @p dst larger than @p mtu: returns whether the path MTU
// went down.
bool pbl_net__pmtu_update(struct pbl_net__if *nif, const struct pbl_net_sockaddr *dst,
                          uint32_t mtu);

// Monotonic time of the stack, in milliseconds.
uint64_t pbl_net__now_ms(void);

// Takes the stack's lock, under which all its state is: returns false, without taking it, before
// the stack starts.
bool pbl_net__lock(void);
void pbl_net__unlock(void);

// Interfaces
extern struct pbl_net__if pbl_net__ifs[CONFIG_NET_IFACES];

#define PBL_NET__IF_FOREACH(nif)                                                              \
  for (struct pbl_net__if *nif = pbl_net__ifs; nif < &pbl_net__ifs[CONFIG_NET_IFACES]; nif++) \
    if (nif->index != 0U)

void pbl_net__if_reset(void);
// Has the subscribers told that @p events, of enum pbl_net_event, happened on @p nif. Provided by
// the core.
void pbl_net__event(struct pbl_net__if *nif, uint32_t events);
// Tells that the link of an interface with a link layer came or went. Provided by the core.
void pbl_net__link_changed(struct pbl_net__if *nif, bool up);
// Takes an interface, down and without addresses: NULL when there is none left.
struct pbl_net__if *pbl_net__if_add(const struct pbl_net__if_ops *ops, void *ctx,
                                    const uint8_t mac[PBL_NET__MAC_LEN], uint16_t mtu);
struct pbl_net__if *pbl_net__if_get(uint8_t index);
// The loopback interface, or NULL without one.
struct pbl_net__if *pbl_net__if_loopback(void);
// Adds the loopback interface, with its addresses. Returns NULL without room.
struct pbl_net__if *pbl_net__lo_add(void);
// Takes in what was sent by the loopback interface.
void pbl_net__lo_poll(struct pbl_net__if *nif);
// Has pbl_net__lo_poll() run soon. Provided by the core.
void pbl_net__lo_kick(void);

// Wi-Fi

// Takes the interface of the Wi-Fi controller, wlan0, down until a network is joined: NULL when
// there is none left, or no controller.
struct pbl_net__if *pbl_net__wifi_add(void);
// Takes in the frames the controller holds: returns whether more wait.
bool pbl_net__wifi_poll(void);
// Has pbl_net__wifi_poll() run soon. Provided by the core.
void pbl_net__wifi_kick(void);

// PPP

// Takes the interface of the PPP link, ppp0, down until started: NULL when there is none left.
struct pbl_net__if *pbl_net__ppp_add(void);
// Takes in what was received, runs the timers and sends what waits: returns in how many
// milliseconds to be called again, UINT32_MAX for never.
uint32_t pbl_net__ppp_poll(void);
// Has pbl_net__ppp_poll() run soon; from interrupts too. Provided by the core.
void pbl_net__ppp_kick(void);
// The interface packets to @p dst leave from: the one on whose network it is, the longest prefix
// first, else one with a gateway or a router, else any, one with an address first; of those that
// fit as well, one whose link is up, then the one of the lowest metric. A scope names the
// interface. NULL without interfaces.
struct pbl_net__if *pbl_net__ipv4_route(const struct pbl_net_ipv4_addr *dst);
struct pbl_net__if *pbl_net__ipv6_route(const struct pbl_net_ipv6_addr *dst, uint8_t scope);
struct pbl_net__if *pbl_net__route(const struct pbl_net_sockaddr *dst);
// The interface that has @p addr, or NULL.
struct pbl_net__if *pbl_net__ipv4_owner(const struct pbl_net_ipv4_addr *addr);
struct pbl_net__if *pbl_net__ipv6_owner(const struct pbl_net_ipv6_addr *addr, uint8_t scope);
struct pbl_net__if *pbl_net__owner(const struct pbl_net_sockaddr *addr);
// Whether @p addr is a loopback one, which no other interface than the loopback one reaches.
bool pbl_net__is_loopback(const struct pbl_net_sockaddr *addr);
// Whether packets may leave @p nif from @p addr: an address of its own, or any of the stack for
// the loopback interface.
bool pbl_net__if_sends_from(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *addr);

// Ethernet
void pbl_net__eth_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
int pbl_net__eth_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const uint8_t dst[PBL_NET__MAC_LEN], uint16_t type);

// ARP
void pbl_net__arp_reset(struct pbl_net__if *nif);
void pbl_net__arp_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
int pbl_net__arp_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const struct pbl_net_ipv4_addr *next_hop);
void pbl_net__arp_tick(struct pbl_net__if *nif);
// Gives up the requests in progress, and the packets waiting on them.
void pbl_net__arp_cancel(struct pbl_net__if *nif);
// Broadcasts a request for @p tpa from @p spa: a probe from 0.0.0.0, an announcement from @p tpa.
int pbl_net__arp_request(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *spa,
                         const struct pbl_net_ipv4_addr *tpa);

// IPv4 link-local addresses (RFC 3927), taken while no other address is set
void pbl_net__ipv4ll_reset(struct pbl_net__if *nif);
// Takes a link-local address, unless one is taken or being checked, or another address is set.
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
  uint8_t ttl;
  bool to_us;
  // Sent to a group we are in
  bool mcast;
  // The packet from its header, for errors that quote it
  const uint8_t *pkt;
  size_t pkt_len;
};

// Sets the address, or clears it without @p addr. The connections on one that goes are aborted.
void pbl_net__ipv4_set_addr(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *addr,
                            const struct pbl_net_ipv4_addr *mask,
                            const struct pbl_net_ipv4_addr *gw);
// The address packets to @p dst leave @p nif from: the destination itself by the loopback
// interface, as it is an address of the stack.
const struct pbl_net_ipv4_addr *pbl_net__ipv4_src(const struct pbl_net__if *nif,
                                                  const struct pbl_net_ipv4_addr *dst);
void pbl_net__ipv4_input(struct pbl_net__if *nif, struct pbl_net__buf *b);
// Sends an IGMP message @p b to the group @p dst, with a router alert.
int pbl_net__ipv4_output_igmp(struct pbl_net__if *nif, struct pbl_net__buf *b,
                              const struct pbl_net_ipv4_addr *dst);
bool pbl_net__ipv4_is_mcast(const struct pbl_net_ipv4_addr *a);
void pbl_net__ipv4_mcast_mac(const struct pbl_net_ipv4_addr *g, uint8_t mac[PBL_NET__MAC_LEN]);
// Sends @p b from @p src, or from the address pbl_net__ipv4_src() gives without one.
int pbl_net__ipv4_output(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                         const struct pbl_net_ipv4_addr *src, const struct pbl_net_ipv4_addr *dst);
// As pbl_net__ipv4_output(), with a TTL of @p ttl, or the default for none.
int pbl_net__ipv4_output_ttl(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                             const struct pbl_net_ipv4_addr *src,
                             const struct pbl_net_ipv4_addr *dst, uint8_t ttl);
// Whether @p addr is on the link of our IPv4 address.
bool pbl_net__ipv4_on_link(const struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *addr);
// Sends @p b from no address to all hosts on the link, as DHCP does before it has one.
int pbl_net__ipv4_output_unconfigured(struct pbl_net__if *nif, struct pbl_net__buf *b,
                                      uint8_t proto);
bool pbl_net__ipv4_is_broadcast(const struct pbl_net__if *nif,
                                const struct pbl_net_ipv4_addr *addr);
// The checksum of an upper layer packet, with the pseudo-header.
uint16_t pbl_net__ipv4_cksum(const struct pbl_net_ipv4_addr *src,
                             const struct pbl_net_ipv4_addr *dst, uint8_t proto, const void *data,
                             size_t len);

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
void pbl_net__ipv6_mcast_mac(const struct pbl_net_ipv6_addr *g, uint8_t mac[PBL_NET__MAC_LEN]);

// Clears the addresses and starts over with a new link-local one.
void pbl_net__ipv6_link_up(struct pbl_net__if *nif);
// As pbl_net__ipv6_link_up(), the link-local address made of the interface identifier @p iid that
// the link gave.
void pbl_net__ipv6_link_up_iid(struct pbl_net__if *nif, const uint8_t iid[8]);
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
void pbl_net__nd_reset(struct pbl_net__if *nif);
void pbl_net__nd_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                       const struct pbl_net__ipv6_info *ip);
// Returns 0, or -ENETUNREACH without a route.
int pbl_net__nd_next_hop(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst,
                         struct pbl_net_ipv6_addr *next_hop);
// Whether @p dst is in a prefix of the link, and whether the link has a router.
bool pbl_net__nd_on_link(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst);
bool pbl_net__nd_has_router(const struct pbl_net__if *nif);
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
void pbl_net__mld_reset(struct pbl_net__if *nif);
void pbl_net__mld_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const struct pbl_net__ipv6_info *ip);
// Announces the group of @p addr, just joined.
void pbl_net__mld_join(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *addr);
// Reports the group @p g, which a socket joined, or which the last socket in it left.
void pbl_net__mld_change(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *g, bool join);
void pbl_net__mld_tick(struct pbl_net__if *nif);

// IGMP
void pbl_net__igmp_link_up(struct pbl_net__if *nif);
void pbl_net__igmp_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip);
// Reports the group @p g, which a socket joined, or which the last socket in it left.
void pbl_net__igmp_change(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *g, bool join);
void pbl_net__igmp_tick(struct pbl_net__if *nif);

// Groups sockets joined

// Sets the controller's filter to the groups we are in.
void pbl_net__mcast_update_filter(struct pbl_net__if *nif);
// The slot of group @p a, or -ENOENT.
int pbl_net__mcast_find(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *a);
// Joins group @p a once more: returns its slot, or -ENOBUFS.
int pbl_net__mcast_join(struct pbl_net__if *nif, const struct pbl_net_sockaddr *a);
// Leaves the group of slot @p i once, reporting it gone after the last.
void pbl_net__mcast_leave(struct pbl_net__if *nif, int i);
// Reports the groups of @p family again, as joined, as when the link or an address comes.
void pbl_net__mcast_rejoin(struct pbl_net__if *nif, uint8_t family);
// Whether the group of @p g goes in reports.
bool pbl_net__mcast_reported(const struct pbl_net__group *g);
// Whether we are in the IPv4 group @p g, all hosts included.
bool pbl_net__mcast_joined4(const struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *g);
// Whether a socket joined the IPv6 group @p g.
bool pbl_net__mcast_joined6(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *g);

// Sockets: descriptors of the API, over UDP sockets and TCP connections

// Something changed for socket @p fd: data or room, a connection, an error. Provided by the
// socket layer.
void pbl_net__sock_event(int fd);
// Whether the last message for socket @p fd could not be posted, its queue full.
bool pbl_net__sock_missed(int fd);
void pbl_net__sock_reset(void);
// As pbl_net_recvfrom(), a datagram that does not fit cut to @p len if @p trunc.
int pbl_net__sock_recvfrom(int s, void *buf, size_t len, struct pbl_net_sockaddr *from,
                           pbl_timeout_t timeout, bool trunc);

// What the BSD API keeps of a socket: its calls do not wait, how long they do otherwise, 0 for
// ever, and its options as last set, a keepalive value of 0 being the default
struct pbl_net__bsd_sock {
  bool nonblock;
  bool keepalive;
  bool nodelay;
  uint32_t rcv_ms;
  uint32_t snd_ms;
  struct pbl_net_keepalive ka;
};

// Locked: what the BSD API keeps of socket @p s, and its type, or nullptr if it is not open.
struct pbl_net__bsd_sock *pbl_net__sock_bsd(int s, uint8_t *type);
// Locked: the error the connection of socket @p s failed or ended with, or 0.
int pbl_net__sock_error(int s);

// UDP
struct pbl_net__sock {
  bool used;
  // Socket descriptor
  int8_t fd;
  bool connected;
  uint8_t family;
  // The one interface it sends by and takes from, or 0 for any
  uint8_t ifindex;
  // Bound once the port is set; the address may stay any
  struct pbl_net_sockaddr local;
  struct pbl_net_sockaddr peer;
  // Datagrams waiting, each a struct pbl_net__dgram then its payload, wrapping around
  uint8_t ring[CONFIG_NET_UDP_RX_BYTES];
  size_t ring_head;
  size_t ring_used;
  uint32_t rx_dropped;
  // Groups joined, by slot of each interface
  uint32_t groups[CONFIG_NET_IFACES];
};

struct pbl_net__dgram {
  struct pbl_net_sockaddr from;
  uint16_t len;
};

extern struct pbl_net__sock pbl_net__socks[CONFIG_NET_UDP_SOCKETS];

void pbl_net__udp_reset(void);
void pbl_net__udp4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip);
void pbl_net__udp6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv6_info *ip);
// Returns a free socket of @p family for descriptor @p fd, or -EMFILE.
int pbl_net__udp_open(uint8_t family, int fd);
void pbl_net__udp_close(struct pbl_net__sock *sk);
// As pbl_net_bind(), a port of 0 picking one.
int pbl_net__udp_bind(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *addr);
// As pbl_net_join() and pbl_net_leave().
int pbl_net__udp_join(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *group);
int pbl_net__udp_leave(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *group);
// Sends @p len bytes of @p data by @p nif from port and address @p from, any address picked as
// for @p to, with a TTL or hop limit of @p ttl, or the default for none: the length sent, or a
// negative errno.
int pbl_net__udp_output(struct pbl_net__if *nif, const struct pbl_net_sockaddr *from,
                        const struct pbl_net_sockaddr *to, const void *data, size_t len,
                        uint8_t ttl);
// As pbl_net_sendto(), @p to given: the length sent, or a negative errno, -ENETDOWN for a link
// that is down.
int pbl_net__udp_send(struct pbl_net__sock *sk, const void *data, size_t len,
                      const struct pbl_net_sockaddr *to);
// Takes the next datagram: its length, -EAGAIN without one, or -EMSGSIZE if it does not fit,
// unless @p trunc cuts it to @p len.
int pbl_net__udp_recv(struct pbl_net__sock *sk, void *buf, size_t len,
                      struct pbl_net_sockaddr *from, bool trunc);

// TCP
enum pbl_net__tcp_state {
  PBL_NET__TCP_FREE,
  // Done, kept for its socket to see how it ended
  PBL_NET__TCP_CLOSED,
  PBL_NET__TCP_LISTEN,
  PBL_NET__TCP_SYN_SENT,
  PBL_NET__TCP_SYN_RCVD,
  PBL_NET__TCP_ESTABLISHED,
  PBL_NET__TCP_FIN_WAIT_1,
  PBL_NET__TCP_FIN_WAIT_2,
  PBL_NET__TCP_CLOSE_WAIT,
  PBL_NET__TCP_CLOSING,
  PBL_NET__TCP_LAST_ACK,
  PBL_NET__TCP_TIME_WAIT,
};

// Out-of-order data waiting in the receive buffer, as ranges past what is in order
#define PBL_NET__TCP_HOLES 4U

struct pbl_net__tcp_range {
  uint32_t start;
  uint32_t end;
};

struct pbl_net__tcp_conn {
  uint8_t state;
  uint8_t family;
  // Interface its segments go through, 0 before there is one
  uint8_t ifindex;
  // Kept to that interface by its socket
  bool if_bound;
  // Socket descriptor, or -1 for a connection no socket has: closed, or waiting to be accepted
  int8_t fd;
  // Listener of a connection not accepted yet, or -1
  int8_t listener;
  uint8_t backlog;
  // Error the socket gets: -ECONNRESET, -ECONNREFUSED or -ETIMEDOUT
  int8_t err;
  bool fin_queued;
  bool fin_sent;
  bool fin_received;
  bool ack_now;
  bool wscale_ok;
  bool rtt_timing;
  bool in_recovery;
  // Small segments go at once
  bool nodelay;
  uint8_t snd_wscale;
  uint8_t retries;
  uint8_t dupacks;
  uint8_t unacked_segs;
  uint16_t mss;
  // Keepalive, off with an idle time of 0, and the probes sent unanswered
  uint16_t ka_idle_s;
  uint16_t ka_interval_s;
  uint8_t ka_count;
  uint8_t ka_probes;
  struct pbl_net_sockaddr local;
  struct pbl_net_sockaddr remote;

  uint32_t iss;
  uint32_t snd_una;
  uint32_t snd_nxt;
  uint32_t snd_max;
  uint32_t snd_wnd;
  uint32_t max_snd_wnd;
  uint32_t snd_wl1;
  uint32_t snd_wl2;
  uint32_t cwnd;
  uint32_t ssthresh;
  uint32_t recover;
  uint32_t rtt_seq;
  uint32_t srtt_ms;
  uint32_t rttvar_ms;
  uint32_t rto_ms;

  uint32_t irs;
  uint32_t rcv_nxt;
  // Right edge of the window advertised, never moved back
  uint32_t rcv_adv;

  // Deadlines in stack milliseconds, 0 when off
  uint64_t rtt_start_ms;
  uint64_t rto_at;
  uint64_t delack_at;
  uint64_t persist_at;
  uint64_t persist_until;
  uint64_t timewait_at;
  uint64_t ka_at;

  // Bytes from snd_una on, sent or not
  uint8_t tx[CONFIG_NET_TCP_TX_BYTES];
  size_t tx_head;
  size_t tx_len;
  // Bytes in order from the application's next read on, then room for those out of order
  uint8_t rx[CONFIG_NET_TCP_RX_BYTES];
  size_t rx_head;
  size_t rx_len;
  struct pbl_net__tcp_range ooo[PBL_NET__TCP_HOLES];
  uint8_t num_ooo;
};

extern struct pbl_net__tcp_conn pbl_net__tcp_conns[CONFIG_NET_TCP_CONNS];

void pbl_net__tcp_reset(void);
void pbl_net__tcp4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip);
void pbl_net__tcp6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv6_info *ip);
// Runs the timers of the connections. Returns whether any is armed.
bool pbl_net__tcp_tick(void);
// Probes the connections idle for long enough. Seconds are its resolution, so that those
// connections do not keep pbl_net__tcp_tick() running.
void pbl_net__tcp_keepalive_tick(void);
// Asks for pbl_net__tcp_tick() to run soon, a timer being armed. Provided by the core.
void pbl_net__tcp_kick(void);
// Aborts the connections on @p addr, which is no longer ours: they end with -ECONNABORTED.
void pbl_net__tcp_addr_gone(const struct pbl_net_sockaddr *addr);

// The API of a connection, as the socket layer calls it: conn is its index.
// Returns a free connection of @p family for descriptor @p fd, or -EMFILE.
int pbl_net__tcp_open(uint8_t family, int fd);
int pbl_net__tcp_bind(int conn, const struct pbl_net_sockaddr *addr);
int pbl_net__tcp_listen(int conn, int backlog);
// Hands an established connection of listener @p conn to descriptor @p fd: its index, or -EAGAIN.
int pbl_net__tcp_accept(int conn, int fd, struct pbl_net_sockaddr *from);
// Starts connecting: 0, or a negative errno.
int pbl_net__tcp_connect(int conn, const struct pbl_net_sockaddr *addr);
// 0 once established, -EINPROGRESS while connecting, or the error it ended with.
int pbl_net__tcp_status(int conn);
// Bytes queued, or a negative errno: -EAGAIN without room.
int pbl_net__tcp_send(int conn, const void *data, size_t len);
// Bytes read, 0 at the end of the stream, or a negative errno: -EAGAIN without data.
int pbl_net__tcp_recv(int conn, void *buf, size_t len);
int pbl_net__tcp_shutdown(int conn);
// Gives the connection up: it finishes on its own, or is reset with data left unread.
void pbl_net__tcp_close(int conn);
int pbl_net__tcp_peer(int conn, struct pbl_net_sockaddr *addr);
void pbl_net__tcp_local(int conn, struct pbl_net_sockaddr *addr);
// As pbl_net_bind_to_if(), @p ifindex an interface or 0.
int pbl_net__tcp_bind_to_if(int conn, uint8_t ifindex);
// As pbl_net_set_keepalive(), @p ka checked.
void pbl_net__tcp_set_keepalive(int conn, const struct pbl_net_keepalive *ka);
// As pbl_net_set_nodelay().
void pbl_net__tcp_set_nodelay(int conn, bool on);
// A router could not forward a segment from @p local to @p remote, of sequence number @p seq,
// larger than @p mtu: taken if a connection has that segment in flight.
void pbl_net__tcp_pmtu(struct pbl_net__if *nif, const struct pbl_net_sockaddr *local,
                       const struct pbl_net_sockaddr *remote, uint32_t seq, uint32_t mtu);
// What the socket of @p conn is ready for, as pbl_net_poll() events.
uint8_t pbl_net__tcp_poll(int conn);

// DHCPv4 client
void pbl_net__dhcp_reset(struct pbl_net__if *nif);
// Starts the client from the beginning, or stops it, giving the address up.
void pbl_net__dhcp_start(struct pbl_net__if *nif);
void pbl_net__dhcp_stop(struct pbl_net__if *nif);
bool pbl_net__dhcp_running(const struct pbl_net__if *nif);
// The link came up: the client starts over, as the link may be another one.
void pbl_net__dhcp_link_up(struct pbl_net__if *nif);
// A message from a server: the UDP payload of a datagram from port 67 to 68.
void pbl_net__dhcp_input(struct pbl_net__if *nif, const uint8_t *data, size_t len);
// An ARP packet from another host, for the conflict check of an offered address.
void pbl_net__dhcp_arp(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *spa,
                       const struct pbl_net_ipv4_addr *tpa, bool request);
void pbl_net__dhcp_tick(struct pbl_net__if *nif);

// DNS
#define PBL_NET__DNS_NAME_MAX  255U
#define PBL_NET__DNS_TYPE_A    1U
#define PBL_NET__DNS_TYPE_AAAA 28U

void pbl_net__dns_reset(void);
// Replaces the servers of @p source with @p n of @p addrs, for @p lifetime_s seconds or
// UINT32_MAX for ever; none removes them. Static ones are of no interface: @p nif is NULL.
void pbl_net__dns_set_servers(struct pbl_net__if *nif, uint8_t source,
                              const struct pbl_net_sockaddr *addrs, size_t n, uint32_t lifetime_s);
// Keeps DNS server @p addr, advertised by a router, for @p lifetime_s seconds more or UINT32_MAX
// for ever; 0 removes it. The others stay.
void pbl_net__dns_update_rdnss(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *addr,
                               uint32_t lifetime_s);
// @p name as a DNS name on the wire, lowercase: its length, or -EINVAL for a name that cannot be.
int pbl_net__dns_encode_name(const char *name, uint8_t out[PBL_NET__DNS_NAME_MAX]);
// Reads the name at @p *off of @p msg, following compression pointers, into @p out lowercase, and
// its length into @p out_len. Each pointer must point before itself, so that names end; @p *off
// moves past the name where it is. Returns false for a name that is malformed.
bool pbl_net__dns_read_name(const uint8_t *msg, size_t len, size_t *off, uint8_t *out,
                            size_t *out_len);
// Takes the response @p msg to query @p id for @p qname of @p qtype: the number of addresses
// written to @p addrs, their TTL in @p ttl_s, -ENOENT for no such name or no address of the
// type, -EAGAIN for a server failure, or -EBADMSG for a message that is malformed or not the
// answer to the query.
int pbl_net__dns_parse(const uint8_t *msg, size_t len, uint16_t id, const uint8_t *qname,
                       size_t qname_len, uint16_t qtype, struct pbl_net_sockaddr *addrs, size_t max,
                       uint32_t *ttl_s);

// Multicast DNS
#define PBL_NET__MDNS_PORT 5353U

// DHCP server
void pbl_net__dhcp_server_reset(void);
// Whether the server runs on @p nif.
bool pbl_net__dhcp_server_on(const struct pbl_net__if *nif);
void pbl_net__dhcp_server_input(struct pbl_net__if *nif, const uint8_t *data, size_t len);

void pbl_net__mdns_reset(void);
// Whether the responder runs on @p nif.
bool pbl_net__mdns_on(const struct pbl_net__if *nif);
// Takes a datagram from @p src to port 5353 at @p dst, a group or our address, sent from the link.
void pbl_net__mdns_input(struct pbl_net__if *nif, const struct pbl_net_sockaddr *src,
                         const struct pbl_net_sockaddr *dst, const uint8_t *msg, size_t len);
// Probes, announces and checks the addresses: returns in how many milliseconds to be called again,
// UINT32_MAX for never.
uint32_t pbl_net__mdns_tick(void);
// Has pbl_net__mdns_tick() called now.
void pbl_net__mdns_kick(void);

// SNTP
// Takes an answer to the query sent with @p nonce as its transmit timestamp: when the server
// received the query and sent the answer, in milliseconds since 1970. Returns 0, -ECONNREFUSED for
// a kiss-o'-death, -EAGAIN for a server not synchronized, or -EBADMSG for a message that is
// malformed or not the answer.
int pbl_net__sntp_parse(const uint8_t *msg, size_t len, const uint8_t nonce[8], uint64_t *rx_ms,
                        uint64_t *tx_ms);
