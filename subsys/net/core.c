/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifdef CONFIG_ETHERNET
#include <pbl/drivers/net/ethernet.h>
#endif
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/net/net.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(net, CONFIG_NET_LOG_LEVEL);

// Frames taken per run of the receive work, so timers and callers get the lock in between
#define RX_BUDGET 16U
#define TICK_MS   1000U
// The TCP timers, run only while one is armed
#define TCP_TICK_MS 100U

static PBL_WORKQ_DEFINE(s_workq);
PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_NET_THREAD_STACK_SIZE);
static struct pbl_thread s_thread;

// Held by the network thread while it works and by callers of the API: the stack's state is
// touched under it only
static PBL_MUTEX_DEFINE(s_lock);

static bool s_started;
static struct pbl_net_event_sub *s_subs;
// The subscription to call next, kept valid by pbl_net_unsubscribe()
static struct pbl_net_event_sub *s_next_sub;
// Held by the network thread while it calls a subscription, taken under s_lock
static PBL_MUTEX_DEFINE(s_sub_lock);
static struct pbl_work s_event_work;
#ifdef CONFIG_NET_LOOPBACK
static struct pbl_work s_lo_work;
#endif
#ifdef CONFIG_NET_WIFI
static struct pbl_work s_wifi_work;
#endif
#ifdef CONFIG_NET_PPP
static struct pbl_work s_ppp_work;
static struct pbl_delayed_work s_ppp_timer;
#endif
static struct pbl_delayed_work s_tick;
static struct pbl_delayed_work s_tcp_tick;
static bool s_tcp_ticking;
#ifdef CONFIG_NET_MDNS
static struct pbl_delayed_work s_mdns_tick;
#endif

// The echo request awaiting its reply
static struct {
  pbl_net_ping_cb_t cb;
  void *arg;
  uint64_t start_ms;
  uint32_t rtt_ms;
  bool replied;
  uint16_t seq;
} s_ping;
static struct pbl_work s_ping_work;
static struct pbl_delayed_work s_ping_timeout;

static void prv_ping_work(struct pbl_work *work);

uint64_t pbl_net__now_ms(void) {
  return pbl_uptime_ms();
}

bool pbl_net__lock(void) {
  if (!s_started) {
    return false;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  return true;
}

void pbl_net__unlock(void) {
  pbl_mutex_unlock(&s_lock);
}

void pbl_net__tcp_kick(void) {
  if (!s_tcp_ticking) {
    s_tcp_ticking = true;
    pbl_delayed_work_schedule(&s_workq, &s_tcp_tick, PBL_MSEC(TCP_TICK_MS));
  }
}

void pbl_net__link_changed(struct pbl_net__if *nif, bool up) {
  if (nif->link_up == up) {
    return;
  }

  nif->link_up = up;
  // The link may be another one now: neighbors are forgotten, addresses checked again, routers
  // found again
  if (up) {
    pbl_net__arp_reset(nif);
    pbl_net__igmp_link_up(nif);
    pbl_net__ipv4ll_link_up(nif);
    pbl_net__ipv6_link_up(nif);
    pbl_net__dhcp_link_up(nif);
  }
  pbl_net__event(nif, PBL_NET_EVENT_LINK);

  PBL_LOG_DBG("%s: link %s", nif->name, up ? "up" : "down");
}

#ifdef CONFIG_ETHERNET
static_assert(PBL_ETH_MTU == PBL_NET__MTU);

// An Ethernet controller and its interface
struct prv_eth {
  const struct pbl_eth *eth;
  struct pbl_net__if *nif;
  struct pbl_work rx_work;
};

static struct prv_eth s_eths[CONFIG_NET_IFACES];

// Frames that find no free buffer are read here and dropped, so the controller keeps receiving
static uint8_t s_drain[PBL_ETH_FRAME_MAX];

static int prv_eth_send(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  const struct pbl_eth_buf frame = {pbl_net__buf_data(b), b->len};
  int ret;

  ret = pbl_eth_send(nif->ctx, &frame, 1U,
                     (b->flags & PBL_NET__BUF_TX_CSUM) != 0U ? PBL_ETH_TX_CSUM : 0U);
  if (ret != 0) {
    nif->stats.tx_dropped++;
  }

  pbl_net__buf_free(b);

  return ret;
}

static void prv_eth_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                               size_t num_mcast) {
  int ret = pbl_eth_set_filter(nif->ctx, 0U, mcast, num_mcast);

  if (ret != 0) {
    PBL_LOG_ERR("Multicast filter failed (%d)", ret);
  }
}

static const struct pbl_net__if_ops s_eth_ops = {
  .send = prv_eth_send,
  .set_filter = prv_eth_set_filter,
};

static void prv_rx_work(struct pbl_work *work) {
  struct prv_eth *e = PBL_CONTAINER_OF(work, struct prv_eth, rx_work);
  uint32_t n;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  for (n = 0U; n < RX_BUDGET; n++) {
    struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
    int ret;

    if (b == nullptr) {
      ret = pbl_eth_recv(e->eth, s_drain, sizeof(s_drain));
      if (ret < 0) {
        break;
      }
      e->nif->stats.rx_dropped++;
      continue;
    }

    ret = pbl_eth_recv(e->eth, b->data, sizeof(b->data));
    if (ret < 0) {
      pbl_net__buf_free(b);
      if (ret == -EMSGSIZE) {
        continue;
      }
      break;
    }

    b->len = (uint16_t)ret;
    pbl_net__eth_input(e->nif, b);
  }

  pbl_mutex_unlock(&s_lock);

  if (n == RX_BUDGET) {
    pbl_work_submit(&s_workq, &e->rx_work);
  }
}

static void prv_rx_ready(const struct pbl_eth *eth, void *arg) {
  struct prv_eth *e = arg;

  pbl_work_submit(&s_workq, &e->rx_work);
}

static void prv_link_changed(const struct pbl_eth *eth, bool up, void *arg) {
  struct prv_eth *e = arg;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  pbl_net__link_changed(e->nif, up);
  pbl_mutex_unlock(&s_lock);
}

static const struct pbl_eth_callbacks s_eth_callbacks = {
  .rx_ready = prv_rx_ready,
  .link_changed = prv_link_changed,
};

// An interface for each Ethernet controller, as far as there is room
static void prv_add_eths(void) {
  const struct pbl_device *dev;
  size_t n = 0U;

  PBL_DEVICE_CLASS_FOREACH(&pbl_eth_class, dev) {
    struct prv_eth *e = &s_eths[n];
    uint8_t mac[PBL_NET__MAC_LEN];

    if (n == PBL_ARRAY_SIZE(s_eths)) {
      PBL_LOG_WRN("More Ethernet controllers than interfaces");
      break;
    }

    e->eth = PBL_CONTAINER_OF(dev, struct pbl_eth, dev);
    pbl_eth_get_addr(e->eth, mac);
    e->nif = pbl_net__if_add(&s_eth_ops, (void *)e->eth, mac, PBL_NET__MTU);
    e->nif->tx_csum = (pbl_eth_get_caps(e->eth) & PBL_ETH_CAP_TX_CSUM) != 0U;
    (void)snprintf(e->nif->name, sizeof(e->nif->name), "eth%u", (unsigned int)n);
    pbl_net__ipv4ll_start(e->nif);
    pbl_work_init(&e->rx_work, prv_rx_work);
    n++;
  }
}

static int prv_start_eths(void) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_eths) && s_eths[i].eth != nullptr; i++) {
    int ret;

    pbl_eth_set_callbacks(s_eths[i].eth, &s_eth_callbacks, &s_eths[i]);

    ret = pbl_eth_start(s_eths[i].eth);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}
#endif

void pbl_net__event(struct pbl_net__if *nif, uint32_t events) {
  nif->events |= (uint8_t)events;
  pbl_work_submit(&s_workq, &s_event_work);
#ifdef CONFIG_NET_MDNS
  pbl_net__mdns_kick();
#endif
}

// Runs on the network thread, without the lock: the callbacks may call the API
static void prv_event_work(struct pbl_work *work) {
  uint8_t events[CONFIG_NET_IFACES];

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(events); i++) {
    events[i] = pbl_net__ifs[i].events;
    pbl_net__ifs[i].events = 0U;
  }
  pbl_mutex_unlock(&s_lock);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(events); i++) {
    struct pbl_net_event_sub *sub;

    if (events[i] == 0U) {
      continue;
    }

    pbl_mutex_lock(&s_lock, PBL_FOREVER);
    for (sub = s_subs; sub != nullptr; sub = s_next_sub) {
      pbl_net_event_cb_t cb = sub->cb;
      void *arg = sub->arg;

      s_next_sub = sub->next;
      pbl_mutex_lock(&s_sub_lock, PBL_FOREVER);
      pbl_mutex_unlock(&s_lock);

      cb((int)i + 1, events[i], arg);

      pbl_mutex_unlock(&s_sub_lock);
      pbl_mutex_lock(&s_lock, PBL_FOREVER);
    }
    pbl_mutex_unlock(&s_lock);
  }
}

void pbl_net_subscribe(struct pbl_net_event_sub *sub) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  sub->next = s_subs;
  s_subs = sub;
  pbl_mutex_unlock(&s_lock);
}

void pbl_net_unsubscribe(struct pbl_net_event_sub *sub) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (struct pbl_net_event_sub **p = &s_subs; *p != nullptr; p = &(*p)->next) {
    if (*p == sub) {
      *p = sub->next;
      break;
    }
  }
  if (s_next_sub == sub) {
    s_next_sub = sub->next;
  }
  pbl_mutex_unlock(&s_lock);

  // Waits for a call in progress, unless made by it
  pbl_mutex_lock(&s_sub_lock, PBL_FOREVER);
  pbl_mutex_unlock(&s_sub_lock);
}

static void prv_tick(struct pbl_work *work) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  PBL_NET__IF_FOREACH(nif) {
    if (nif->loopback) {
      continue;
    }
    pbl_net__arp_tick(nif);
    pbl_net__ipv4ll_tick(nif);
    pbl_net__nd_tick(nif);
    pbl_net__mld_tick(nif);
    pbl_net__igmp_tick(nif);
    pbl_net__dhcp_tick(nif);
  }
  pbl_net__tcp_keepalive_tick();
  pbl_mutex_unlock(&s_lock);

  pbl_delayed_work_schedule_next(&s_tick, pbl_ms_to_ticks(TICK_MS));
}

#ifdef CONFIG_NET_LOOPBACK
static void prv_lo_work(struct pbl_work *work) {
  struct pbl_net__if *nif;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  nif = pbl_net__if_loopback();
  if (nif != nullptr) {
    pbl_net__lo_poll(nif);
  }
  pbl_mutex_unlock(&s_lock);
}

void pbl_net__lo_kick(void) {
  pbl_work_submit(&s_workq, &s_lo_work);
}
#endif

#ifdef CONFIG_NET_WIFI
static void prv_wifi_work(struct pbl_work *work) {
  bool more;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  more = pbl_net__wifi_poll();
  pbl_mutex_unlock(&s_lock);

  if (more) {
    pbl_work_submit(&s_workq, &s_wifi_work);
  }
}

void pbl_net__wifi_kick(void) {
  pbl_work_submit(&s_workq, &s_wifi_work);
}
#endif

#ifdef CONFIG_NET_PPP
static void prv_ppp_work(struct pbl_work *work) {
  uint32_t ms;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ms = pbl_net__ppp_poll();
  pbl_mutex_unlock(&s_lock);

  if (ms != UINT32_MAX) {
    (void)pbl_delayed_work_reschedule(&s_workq, &s_ppp_timer, PBL_MSEC(ms));
  }
}

void pbl_net__ppp_kick(void) {
  pbl_work_submit(&s_workq, &s_ppp_work);
}
#endif

static void prv_tcp_tick(struct pbl_work *work) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  s_tcp_ticking = pbl_net__tcp_tick();
  if (s_tcp_ticking) {
    pbl_delayed_work_schedule_next(&s_tcp_tick, pbl_ms_to_ticks(TCP_TICK_MS));
  }
  pbl_mutex_unlock(&s_lock);
}

#ifdef CONFIG_NET_MDNS
static void prv_mdns_tick(struct pbl_work *work) {
  uint32_t ms;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ms = pbl_net__mdns_tick();
  pbl_mutex_unlock(&s_lock);

  if (ms != UINT32_MAX) {
    (void)pbl_delayed_work_schedule(&s_workq, &s_mdns_tick, PBL_MSEC(ms));
  }
}

void pbl_net__mdns_kick(void) {
  (void)pbl_delayed_work_reschedule(&s_workq, &s_mdns_tick, PBL_NO_WAIT);
}
#endif

int pbl_net_init(void) {
  const struct pbl_thread_attr attr = {
    .name = "net",
    .entry = pbl_workq_thread,
    .arg = &s_workq,
    .prio = CONFIG_NET_THREAD_PRIO,
    .privileged = true,
    .stack = s_stack,
    .stack_size = sizeof(s_stack),
  };
  int ret;

  if (s_started) {
    return -EALREADY;
  }

  ret = pbl_net__random_init();
  if (ret != 0) {
    return ret;
  }

  pbl_net__buf_init();
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__pmtu_reset();
  pbl_net__ping_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_net__dns_reset();
#ifdef CONFIG_NET_MDNS
  pbl_net__mdns_reset();
#endif
#ifdef CONFIG_NET_DHCP_SERVER
  pbl_net__dhcp_server_reset();
#endif

  pbl_net__if_reset();
#ifdef CONFIG_ETHERNET
  prv_add_eths();
#endif

#ifdef CONFIG_NET_LOOPBACK
  if (pbl_net__lo_add() == nullptr) {
    PBL_LOG_WRN("No interface left for loopback");
  }
  pbl_work_init(&s_lo_work, prv_lo_work);
#endif

#ifdef CONFIG_NET_WIFI
  if (pbl_net__wifi_add() == nullptr) {
    PBL_LOG_WRN("No interface left for Wi-Fi");
  }
  pbl_work_init(&s_wifi_work, prv_wifi_work);
#endif

#ifdef CONFIG_NET_PPP
  if (pbl_net__ppp_add() == nullptr) {
    PBL_LOG_WRN("No interface left for PPP");
  }
  pbl_work_init(&s_ppp_work, prv_ppp_work);
  pbl_delayed_work_init(&s_ppp_timer, prv_ppp_work);
#endif

  if (pbl_net__if_get(1U) == nullptr) {
    return -ENODEV;
  }

  pbl_work_init(&s_event_work, prv_event_work);
  pbl_work_init(&s_ping_work, prv_ping_work);
  pbl_delayed_work_init(&s_ping_timeout, prv_ping_work);
  pbl_delayed_work_init(&s_tick, prv_tick);
  pbl_delayed_work_init(&s_tcp_tick, prv_tcp_tick);
#ifdef CONFIG_NET_MDNS
  pbl_delayed_work_init(&s_mdns_tick, prv_mdns_tick);
#endif

  ret = pbl_thread_create(&s_thread, &attr);
  if (ret != 0) {
    return ret;
  }

#ifdef CONFIG_ETHERNET
  ret = prv_start_eths();
  if (ret != 0) {
    return ret;
  }
#endif

  pbl_delayed_work_schedule(&s_workq, &s_tick, PBL_MSEC(TICK_MS));
  s_started = true;

  return 0;
}

static int prv_lock_if(int ifindex, struct pbl_net__if **nif);

// As prv_lock_if(), for an interface whose configuration can be set
static int prv_lock_cfg_if(int ifindex, struct pbl_net__if **nif) {
  int ret = prv_lock_if(ifindex, nif);

  if (ret == 0 && ((*nif)->loopback || (*nif)->p2p)) {
    pbl_mutex_unlock(&s_lock);
    return -EOPNOTSUPP;
  }

  return ret;
}

// Takes the lock and gives the interface, or an error without taking it
static int prv_lock_if(int ifindex, struct pbl_net__if **nif) {
  if (!s_started) {
    return -ENETDOWN;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  *nif = ifindex > 0 && ifindex <= UINT8_MAX ? pbl_net__if_get((uint8_t)ifindex) : nullptr;
  if (*nif == nullptr) {
    pbl_mutex_unlock(&s_lock);
    return -ENODEV;
  }

  return 0;
}

int pbl_net_if_by_name(const char *name) {
  int ret = -ENODEV;

  if (!s_started) {
    return -ENODEV;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  PBL_NET__IF_FOREACH(nif) {
    if (strcmp(nif->name, name) == 0) {
      ret = nif->index;
      break;
    }
  }
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_if_next(int ifindex) {
  int ret = 0;

  if (!s_started || ifindex < 0) {
    return 0;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  PBL_NET__IF_FOREACH(nif) {
    if (nif->index > ifindex) {
      ret = nif->index;
      break;
    }
  }
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_if_get_info(int ifindex, struct pbl_net_if_info *info) {
  struct pbl_net__if *nif;
  int ret = prv_lock_if(ifindex, &nif);

  if (ret != 0) {
    return -ENODEV;
  }

  *info = (struct pbl_net_if_info){.mtu = nif->mtu, .metric = nif->metric, .link_up = nif->link_up};
  memcpy(info->name, nif->name, sizeof(info->name));
  memcpy(info->mac, nif->mac, sizeof(info->mac));
  pbl_mutex_unlock(&s_lock);

  return 0;
}

int pbl_net_if_set_metric(int ifindex, uint16_t metric) {
  struct pbl_net__if *nif;
  int ret = prv_lock_if(ifindex, &nif);

  if (ret != 0) {
    return -ENODEV;
  }

  nif->metric = metric;
  pbl_mutex_unlock(&s_lock);

  return 0;
}

// A host address: not unspecified, loopback, multicast or reserved, nor the network or broadcast
// address of its prefix
static bool prv_valid_host(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *m) {
  bool host_zero = true, host_ones = true;

  if (a->b[0] == 0U || a->b[0] == 127U || a->b[0] >= 224U) {
    return false;
  }

  for (size_t i = 0U; i < sizeof(a->b); i++) {
    host_zero = host_zero && (a->b[i] & (uint8_t)~m->b[i]) == 0U;
    host_ones = host_ones && (a->b[i] | m->b[i]) == 0xFFU;
  }

  return !host_zero && !host_ones;
}

int pbl_net_set_ipv4(int ifindex, const struct pbl_net_ipv4_config *cfg) {
  struct pbl_net__if *nif;
  int ret;
  struct pbl_net_ipv4_addr mask = {0};
  bool has_gw = memcmp(cfg->gateway.b, (uint8_t[4]){0}, 4U) != 0;

  if (cfg->prefix_len < 1U || cfg->prefix_len > 30U) {
    return -EINVAL;
  }

  for (uint8_t i = 0U; i < cfg->prefix_len; i++) {
    mask.b[i / 8U] |= (uint8_t)(0x80U >> (i % 8U));
  }

  if (!prv_valid_host(&cfg->addr, &mask) || (has_gw && !prv_valid_host(&cfg->gateway, &mask))) {
    return -EINVAL;
  }

  for (size_t i = 0U; has_gw && i < 4U; i++) {
    if ((cfg->gateway.b[i] & mask.b[i]) != (cfg->addr.b[i] & mask.b[i])) {
      return -EINVAL;
    }
  }

  if (has_gw && memcmp(cfg->gateway.b, cfg->addr.b, 4U) == 0) {
    return -EINVAL;
  }

  ret = prv_lock_cfg_if(ifindex, &nif);
  if (ret != 0) {
    return ret;
  }

  pbl_net__dhcp_stop(nif);
  pbl_net__ipv4ll_stop(nif);
  pbl_net__ipv4_set_addr(nif, &cfg->addr, &mask, &cfg->gateway);
  pbl_mutex_unlock(&s_lock);

  return 0;
}

int pbl_net_clear_ipv4(int ifindex) {
  struct pbl_net__if *nif;
  int ret = prv_lock_cfg_if(ifindex, &nif);

  if (ret != 0) {
    return ret;
  }

  pbl_net__dhcp_stop(nif);
  pbl_net__ipv4ll_stop(nif);
  pbl_net__ipv4_set_addr(nif, nullptr, nullptr, nullptr);
  pbl_net__ipv4ll_start(nif);
  pbl_mutex_unlock(&s_lock);

  return 0;
}

int pbl_net_dhcp_start(int ifindex) {
  struct pbl_net__if *nif;
  int ret = prv_lock_cfg_if(ifindex, &nif);

  if (ret != 0) {
    return ret;
  }

  pbl_net__dhcp_stop(nif);
  // An address set goes; a link-local one stays until a lease comes
  if (!nif->ipv4_ll) {
    pbl_net__ipv4_set_addr(nif, nullptr, nullptr, nullptr);
  }
  pbl_net__dhcp_start(nif);
  pbl_mutex_unlock(&s_lock);

  return 0;
}

int pbl_net_dhcp_stop(int ifindex) {
  struct pbl_net__if *nif;
  int ret = prv_lock_cfg_if(ifindex, &nif);

  if (ret != 0) {
    return ret;
  }

  if (pbl_net__dhcp_running(nif)) {
    pbl_net__dhcp_stop(nif);
    pbl_net__ipv4ll_start(nif);
  }
  pbl_mutex_unlock(&s_lock);

  return 0;
}

int pbl_net_get_ipv4(int ifindex, struct pbl_net_ipv4_config *cfg) {
  struct pbl_net__if *nif;
  int ret = prv_lock_if(ifindex, &nif);

  if (ret != 0) {
    return -ENODEV;
  }

  if (!nif->ipv4_set) {
    ret = -EADDRNOTAVAIL;
  } else {
    uint8_t len = 0U;

    for (size_t i = 0U; i < 4U; i++) {
      for (uint8_t bit = 0x80U; bit != 0U && (nif->ipv4_mask.b[i] & bit) != 0U; bit >>= 1) {
        len++;
      }
    }

    *cfg = (struct pbl_net_ipv4_config){
      .addr = nif->ipv4_addr,
      .prefix_len = len,
      .gateway = nif->ipv4_gw
    };
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

size_t pbl_net_get_ipv6(int ifindex, struct pbl_net_ipv6_addr *addrs, size_t max) {
  struct pbl_net__if *nif;
  size_t n = 0U;

  if (prv_lock_if(ifindex, &nif) != 0) {
    return 0U;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs) && n < max; i++) {
    const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];

    if (nif->link_up && (ifa->state == PBL_NET__IPV6_ADDR_PREFERRED ||
                         ifa->state == PBL_NET__IPV6_ADDR_DEPRECATED)) {
      addrs[n++] = ifa->addr;
    }
  }

  pbl_mutex_unlock(&s_lock);

  return n;
}

// Runs on the network thread, without the lock: the callback may call the API
static void prv_ping_complete(void) {
  pbl_net_ping_cb_t cb;
  void *arg;
  uint32_t rtt_ms;
  bool replied;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  cb = s_ping.cb;
  arg = s_ping.arg;
  rtt_ms = s_ping.rtt_ms;
  replied = s_ping.replied;
  s_ping.cb = nullptr;
  pbl_net__ping_end();
  // Either may be queued behind the other: it would end the next ping
  (void)pbl_delayed_work_cancel(&s_ping_timeout);
  (void)pbl_work_cancel(&s_ping_work);
  pbl_mutex_unlock(&s_lock);

  if (cb != nullptr) {
    cb(replied ? 0 : -ETIMEDOUT, rtt_ms, arg);
  }
}

static void prv_ping_work(struct pbl_work *work) {
  prv_ping_complete();
}

// Called with the lock held, on the reply
static void prv_ping_replied(void) {
  s_ping.replied = true;
  s_ping.rtt_ms = (uint32_t)(pbl_uptime_ms() - s_ping.start_ms);
  pbl_work_submit(&s_workq, &s_ping_work);
}

static int prv_ping(bool v6, const void *dst, size_t len, uint32_t timeout_ms, pbl_net_ping_cb_t cb,
                    void *arg) {
  struct pbl_net__if *nif;
  int ret;

  if (!s_started) {
    return -ENETDOWN;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_ping.cb != nullptr) {
    pbl_mutex_unlock(&s_lock);
    return -EBUSY;
  }

  s_ping.start_ms = pbl_uptime_ms();
  s_ping.replied = false;
  nif = v6 ? pbl_net__ipv6_route(dst, 0U) : pbl_net__ipv4_route(dst);
  if (nif == nullptr) {
    ret = -EADDRNOTAVAIL;
  } else {
    ret = v6 ? pbl_net__ping_ipv6(nif, dst, s_ping.seq, len, prv_ping_replied)
             : pbl_net__ping_ipv4(nif, dst, s_ping.seq, len, prv_ping_replied);
  }
  s_ping.seq++;
  if (ret == 0) {
    s_ping.cb = cb;
    s_ping.arg = arg;
    pbl_delayed_work_schedule(&s_workq, &s_ping_timeout, PBL_MSEC(timeout_ms));
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_ping_ipv4(const struct pbl_net_ipv4_addr *dst, size_t len, uint32_t timeout_ms,
                      pbl_net_ping_cb_t cb, void *arg) {
  return prv_ping(false, dst, len, timeout_ms, cb, arg);
}

int pbl_net_ping_ipv6(const struct pbl_net_ipv6_addr *dst, size_t len, uint32_t timeout_ms,
                      pbl_net_ping_cb_t cb, void *arg) {
  return prv_ping(true, dst, len, timeout_ms, cb, arg);
}

int pbl_net_get_stats(int ifindex, struct pbl_net_stats *stats) {
  struct pbl_net__if *nif;
  int ret = prv_lock_if(ifindex, &nif);

  if (ret != 0) {
    return -ENODEV;
  }

  *stats = (struct pbl_net_stats){
    .rx_dropped = nif->stats.rx_dropped,
    .tx_dropped = nif->stats.tx_dropped,
    .arp_conflicts = nif->stats.arp_conflicts,
    .dad_failures = nif->stats.dad_failures,
    .pmtu_updates = nif->stats.pmtu_updates,
  };
  pbl_mutex_unlock(&s_lock);

  return 0;
}
