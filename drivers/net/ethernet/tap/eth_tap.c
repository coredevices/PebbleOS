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

uint8_t eth_tap_addr[ETH_TAP_ADDR_LEN];

static uint8_t s_frame[PBL_ETH_FRAME_MAX];
static uint32_t s_flags;
static uint8_t s_mcast[MCAST_MAX][PBL_ETH_ADDR_LEN];
static size_t s_num_mcast;

static void prv_rx_isr(void *arg) {
  pbl_eth_report_rx(TAP_ETH);
}

void eth_tap_rx_ready(void) {
  pbl_posix_irq_run(prv_rx_isr, nullptr);
}

static bool prv_accept(const uint8_t *dst) {
  if ((s_flags & PBL_ETH_FILTER_PROMISC) != 0U ||
      memcmp(dst, eth_tap_addr, PBL_ETH_ADDR_LEN) == 0) {
    return true;
  }

  if ((dst[0] & 0x01U) == 0U) {
    return false;
  }

  if ((s_flags & PBL_ETH_FILTER_ALLMULTI) != 0U) {
    return true;
  }

  // Broadcast is all ones, a multicast address
  if (memcmp(dst, (const uint8_t[PBL_ETH_ADDR_LEN]){0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
             PBL_ETH_ADDR_LEN) == 0) {
    return true;
  }

  for (size_t i = 0U; i < s_num_mcast; i++) {
    if (memcmp(dst, s_mcast[i], PBL_ETH_ADDR_LEN) == 0) {
      return true;
    }
  }

  return false;
}

static int prv_init(const struct pbl_eth *eth, const uint8_t addr[PBL_ETH_ADDR_LEN]) {
  return 0;
}

static int prv_start(const struct pbl_eth *eth) {
  eth_tap_bottom_flush();

  return 0;
}

static int prv_stop(const struct pbl_eth *eth) {
  eth_tap_bottom_flush();

  return 0;
}

static int prv_adjust_link(const struct pbl_eth *eth, const struct pbl_net_phy_link *link) {
  return 0;
}

static int prv_send(const struct pbl_eth *eth, const struct pbl_eth_buf *bufs, size_t num_bufs,
                    size_t len, uint32_t flags) {
  size_t off = 0U;

  for (size_t i = 0U; i < num_bufs; i++) {
    memcpy(&s_frame[off], bufs[i].data, bufs[i].len);
    off += bufs[i].len;
  }

  return eth_tap_bottom_send(s_frame, len) == 0 ? 0 : -EIO;
}

static int prv_recv(const struct pbl_eth *eth, void *buf, size_t len) {
  int ret;

  for (;;) {
    ret = eth_tap_bottom_recv(buf, len);
    if (ret == ETH_TAP_NONE) {
      return -EAGAIN;
    }
    if (ret == ETH_TAP_TOO_BIG) {
      return -EMSGSIZE;
    }
    if (prv_accept(buf)) {
      return ret;
    }
  }
}

static int prv_set_filter(const struct pbl_eth *eth, uint32_t flags,
                          const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast) {
  s_flags = flags;
  s_num_mcast = 0U;

  // As a hash filter would, more groups than fit let all multicast through
  if (num_mcast > MCAST_MAX) {
    s_flags |= PBL_ETH_FILTER_ALLMULTI;
    return 0;
  }

  memcpy(s_mcast, mcast, num_mcast * PBL_ETH_ADDR_LEN);
  s_num_mcast = num_mcast;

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
    .up = eth_tap_bottom_attached(),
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

PBL_NET_PHY_STATE_DEFINE(pbl_net_phy_tap);
static const struct pbl_net_phy pbl_net_phy_tap =
    PBL_NET_PHY_INIT(pbl_net_phy_tap, "tap-phy", nullptr, &s_phy_ops);
PBL_DEVICE_REGISTER(pbl_net_phy_tap, &pbl_net_phy_tap.dev);

PBL_ETH_STATE_DEFINE(pbl_eth_tap);
const struct pbl_eth pbl_eth_tap =
    PBL_ETH_INIT(pbl_eth_tap, "tap", nullptr, &s_eth_ops, &pbl_net_phy_tap, eth_tap_addr);
PBL_DEVICE_REGISTER(pbl_eth_tap, &pbl_eth_tap.dev);
