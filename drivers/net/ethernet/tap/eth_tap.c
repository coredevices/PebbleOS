/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "eth_tap_bottom.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/ethernet/tap.h>
#include <pbl/util/size.h>

#include <pbl_arch_posix.h>

#define MCAST_MAX 16U

static_assert(ETH_TAP_ADDR_LEN == PBL_ETH_ADDR_LEN);

static_assert(CONFIG_ETH_TAP_COUNT <= ETH_TAP_MAX);

uint8_t eth_tap_addr[ETH_TAP_MAX][ETH_TAP_ADDR_LEN];

struct prv_tap {
  uint8_t frame[PBL_ETH_FRAME_MAX];
  uint32_t flags;
  uint8_t mcast[MCAST_MAX][PBL_ETH_ADDR_LEN];
  size_t num_mcast;
};

static struct prv_tap s_taps[CONFIG_ETH_TAP_COUNT];

static const struct pbl_eth *const s_eths[CONFIG_ETH_TAP_COUNT];
static const struct pbl_net_phy *const s_phys[CONFIG_ETH_TAP_COUNT];

static int prv_index(const struct pbl_eth *eth) {
  for (int i = 0; i < CONFIG_ETH_TAP_COUNT; i++) {
    if (s_eths[i] == eth) {
      return i;
    }
  }

  return 0;
}

static void prv_rx_isr(void *arg) {
  pbl_eth_report_rx(arg);
}

void eth_tap_rx_ready(int idx) {
  if (idx < CONFIG_ETH_TAP_COUNT) {
    pbl_posix_irq_run(prv_rx_isr, (void *)s_eths[idx]);
  }
}

static bool prv_accept(int idx, const uint8_t *dst) {
  const struct prv_tap *t = &s_taps[idx];

  if ((t->flags & PBL_ETH_FILTER_PROMISC) != 0U ||
      memcmp(dst, eth_tap_addr[idx], PBL_ETH_ADDR_LEN) == 0) {
    return true;
  }

  if ((dst[0] & 0x01U) == 0U) {
    return false;
  }

  if ((t->flags & PBL_ETH_FILTER_ALLMULTI) != 0U) {
    return true;
  }

  // Broadcast is all ones, a multicast address
  if (memcmp(dst, (const uint8_t[PBL_ETH_ADDR_LEN]){0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
             PBL_ETH_ADDR_LEN) == 0) {
    return true;
  }

  for (size_t i = 0U; i < t->num_mcast; i++) {
    if (memcmp(dst, t->mcast[i], PBL_ETH_ADDR_LEN) == 0) {
      return true;
    }
  }

  return false;
}

static int prv_init(const struct pbl_eth *eth, const uint8_t addr[PBL_ETH_ADDR_LEN]) {
  return 0;
}

static int prv_start(const struct pbl_eth *eth) {
  eth_tap_bottom_flush(prv_index(eth));

  return 0;
}

static int prv_stop(const struct pbl_eth *eth) {
  eth_tap_bottom_flush(prv_index(eth));

  return 0;
}

static int prv_adjust_link(const struct pbl_eth *eth, const struct pbl_net_phy_link *link) {
  return 0;
}

static int prv_send(const struct pbl_eth *eth, const struct pbl_eth_buf *bufs, size_t num_bufs,
                    size_t len, uint32_t flags) {
  int idx = prv_index(eth);
  size_t off = 0U;

  for (size_t i = 0U; i < num_bufs; i++) {
    memcpy(&s_taps[idx].frame[off], bufs[i].data, bufs[i].len);
    off += bufs[i].len;
  }

  return eth_tap_bottom_send(idx, s_taps[idx].frame, len) == 0 ? 0 : -EIO;
}

static int prv_recv(const struct pbl_eth *eth, void *buf, size_t len) {
  int idx = prv_index(eth);
  int ret;

  for (;;) {
    ret = eth_tap_bottom_recv(idx, buf, len);
    if (ret == ETH_TAP_NONE) {
      return -EAGAIN;
    }
    if (ret == ETH_TAP_TOO_BIG) {
      return -EMSGSIZE;
    }
    if (prv_accept(idx, buf)) {
      return ret;
    }
  }
}

static int prv_set_filter(const struct pbl_eth *eth, uint32_t flags,
                          const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast) {
  struct prv_tap *t = &s_taps[prv_index(eth)];

  t->flags = flags;
  t->num_mcast = 0U;

  // As a hash filter would, more groups than fit let all multicast through
  if (num_mcast > MCAST_MAX) {
    t->flags |= PBL_ETH_FILTER_ALLMULTI;
    return 0;
  }

  memcpy(t->mcast, mcast, num_mcast * PBL_ETH_ADDR_LEN);
  t->num_mcast = num_mcast;

  return 0;
}

static const struct pbl_eth_ops s_eth_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .adjust_link = prv_adjust_link,
  .send = prv_send,
  .recv = prv_recv,
  .set_filter = prv_set_filter,
};

static int prv_phy_start(const struct pbl_net_phy *phy, uint32_t adv) {
  return 0;
}

static int prv_phy_stop(const struct pbl_net_phy *phy) {
  return 0;
}

static int prv_phy_get_link(const struct pbl_net_phy *phy, struct pbl_net_phy_link *link) {
  *link = (struct pbl_net_phy_link){
    .up = eth_tap_bottom_attached(phy == s_phys[0] ? 0 : 1),
    .full_duplex = true,
    .speed = PBL_NET_PHY_SPEED_100,
  };

  return 0;
}

static const struct pbl_net_phy_ops s_phy_ops = {
  .start = prv_phy_start,
  .stop = prv_phy_stop,
  .get_link = prv_phy_get_link,
};

#define TAP_DEFINE(idx, sym, phy_sym, _name)                                      \
  PBL_NET_PHY_STATE_DEFINE(phy_sym);                                              \
  static const struct pbl_net_phy phy_sym =                                       \
      PBL_NET_PHY_INIT(phy_sym, _name "-phy", nullptr, &s_phy_ops);               \
  PBL_DEVICE_REGISTER(phy_sym, &phy_sym.dev);                                     \
  PBL_ETH_STATE_DEFINE(sym);                                                      \
  const struct pbl_eth sym =                                                      \
      PBL_ETH_INIT(sym, _name, nullptr, &s_eth_ops, &phy_sym, eth_tap_addr[idx]); \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

TAP_DEFINE(0, pbl_eth_tap, pbl_net_phy_tap, "tap");
#if CONFIG_ETH_TAP_COUNT > 1
TAP_DEFINE(1, pbl_eth_tap_1, pbl_net_phy_tap_1, "tap1");
#endif

static const struct pbl_eth *const s_eths[CONFIG_ETH_TAP_COUNT] = {
  &pbl_eth_tap,
#if CONFIG_ETH_TAP_COUNT > 1
  &pbl_eth_tap_1,
#endif
};

static const struct pbl_net_phy *const s_phys[CONFIG_ETH_TAP_COUNT] = {
  &pbl_net_phy_tap,
#if CONFIG_ETH_TAP_COUNT > 1
  &pbl_net_phy_tap_1,
#endif
};
