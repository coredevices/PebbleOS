/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

static const uint8_t s_broadcast[PBL_NET__MAC_LEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static bool prv_is_multicast(const uint8_t *mac) {
  return (mac[0] & 0x01U) != 0U;
}

void pbl_net__if_init(struct pbl_net__if *nif, const struct pbl_net__if_ops *ops, void *ctx,
                      const uint8_t mac[PBL_NET__MAC_LEN], uint16_t mtu) {
  *nif = (struct pbl_net__if){.ops = ops, .ctx = ctx, .mtu = mtu};
  memcpy(nif->mac, mac, PBL_NET__MAC_LEN);
}

// For us, broadcast, or IPv6 multicast, whose groups IPv6 checks
static bool prv_accept(const struct pbl_net__if *nif, const uint8_t *dst, uint16_t type) {
  if (!prv_is_multicast(dst)) {
    return memcmp(dst, nif->mac, PBL_NET__MAC_LEN) == 0;
  }

  return memcmp(dst, s_broadcast, PBL_NET__MAC_LEN) == 0 ||
         (type == PBL_NET__ETHERTYPE_IPV6 && dst[0] == 0x33U && dst[1] == 0x33U);
}

// Never from a multicast source or from ourselves
void pbl_net__eth_input(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  const uint8_t *dst = pbl_net__rd_bytes(&rd, PBL_NET__MAC_LEN);
  const uint8_t *src = pbl_net__rd_bytes(&rd, PBL_NET__MAC_LEN);
  uint16_t type = pbl_net__rd_be16(&rd);

  if (!pbl_net__rd_ok(&rd) || prv_is_multicast(src) ||
      memcmp(src, nif->mac, PBL_NET__MAC_LEN) == 0 || !prv_accept(nif, dst, type)) {
    nif->stats.rx_dropped++;
    pbl_net__buf_free(b);
    return;
  }

  (void)pbl_net__buf_pull(b, PBL_NET__ETH_HDR_LEN);

  switch (type) {
    case PBL_NET__ETHERTYPE_IPV4:
      pbl_net__ipv4_input(nif, b);
      break;
    case PBL_NET__ETHERTYPE_ARP:
      pbl_net__arp_input(nif, b);
      break;
    case PBL_NET__ETHERTYPE_IPV6:
      pbl_net__ipv6_input(nif, b);
      break;
    default:
      nif->stats.rx_dropped++;
      pbl_net__buf_free(b);
      break;
  }
}

int pbl_net__eth_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const uint8_t dst[PBL_NET__MAC_LEN], uint16_t type) {
  uint8_t *hdr = pbl_net__buf_push(b, PBL_NET__ETH_HDR_LEN);

  if (hdr == nullptr || !nif->link_up) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return hdr == nullptr ? -EMSGSIZE : -ENETDOWN;
  }

  memcpy(hdr, dst, PBL_NET__MAC_LEN);
  memcpy(&hdr[PBL_NET__MAC_LEN], nif->mac, PBL_NET__MAC_LEN);
  pbl_put_be16(type, &hdr[2U * PBL_NET__MAC_LEN]);

  return nif->ops->send(nif, b);
}
