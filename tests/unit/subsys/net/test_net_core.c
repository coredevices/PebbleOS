/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"
#include "cksum.h"
#include "fake_work.h"
#include "net_private.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/ethernet.h>
#include <pbl/drivers/rng.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/work.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>

#include <pbl_test.h>

// The stack as its core runs it: on a fake Ethernet controller, its work run when the test says

#define ETH_LEN 14U
#define IP4_LEN 20U

#define MAX_TX   16
#define MAX_RX   24
#define WORK_MAX 8
#define PING_MS  2000U
#define TICK_MS  1000U
#define TCP_MS   100U

static const uint8_t s_our_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
static const uint8_t s_peer_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};
static const uint8_t s_bcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_peer_ip = {{192, 168, 1, 20}};

static uint64_t s_ms;
static uint32_t s_rng;
static bool s_rng_fails;
static int s_thread_ret;

uint64_t pbl_uptime_ms(void) {
  return s_ms;
}

uint64_t pbl_uptime_ticks(void) {
  return s_ms * PBL_TICK_HZ / 1000U;
}

const struct pbl_rng *const RNG = nullptr;

int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  uint8_t *p = buf;

  if (s_rng_fails) {
    return -EIO;
  }
  for (size_t i = 0U; i < len; i++) {
    p[i] = (uint8_t)(s_rng++ * 37U);
  }

  return 0;
}

int pbl_thread_create(struct pbl_thread *t, const struct pbl_thread_attr *attr) {
  pbl_test_assert_str_eq(attr->name, "net");
  pbl_test_assert(attr->entry == pbl_workq_thread);

  return s_thread_ret;
}

void pbl_workq_thread(void *arg) {
}

// Work submitted, run by prv_run_work()
static struct pbl_work *s_work[WORK_MAX];
static int s_num_work;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  for (int i = 0; i < s_num_work; i++) {
    if (s_work[i] == work) {
      return false;
    }
  }
  pbl_test_assert(s_num_work < WORK_MAX);
  s_work[s_num_work++] = work;

  return true;
}

bool pbl_work_cancel(struct pbl_work *work) {
  for (int i = 0; i < s_num_work; i++) {
    if (s_work[i] == work) {
      memmove(&s_work[i], &s_work[i + 1], (size_t)(s_num_work - i - 1) * sizeof(s_work[0]));
      s_num_work--;
      return true;
    }
  }

  return false;
}

// Runs the work submitted, and what it submits, returning how many ran
static int prv_run_work(void) {
  int n = 0;

  while (s_num_work > 0) {
    struct pbl_work *work = s_work[0];

    memmove(&s_work[0], &s_work[1], (size_t)(s_num_work - 1) * sizeof(s_work[0]));
    s_num_work--;
    work->fn(work);
    pbl_test_assert(++n < 100);
  }

  return n;
}

// The delayed work scheduled with a delay of @p ms, or none
static struct pbl_delayed_work *prv_scheduled(uint32_t ms) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_fake_work_pending); i++) {
    struct pbl_delayed_work *d = s_fake_work_pending[i];

    if (d != nullptr && fake_work_timeout_ms(d) == ms) {
      return d;
    }
  }

  return nullptr;
}

// The fake controller

static uint8_t s_tx[MAX_TX][PBL_ETH_FRAME_MAX];
static size_t s_tx_len[MAX_TX];
static uint32_t s_tx_flags[MAX_TX];
static int s_num_tx;
static int s_send_ret;

static uint8_t s_rx[MAX_RX][PBL_ETH_FRAME_MAX];
static int s_rx_len[MAX_RX];
static int s_rx_head;
static int s_rx_tail;
static int s_num_recv;

static const struct pbl_eth_callbacks *s_cb;
static void *s_cb_arg;
static int s_start_ret;
static int s_filter_ret;
static int s_num_filter;

PBL_DEVICE_CLASS_DEFINE(pbl_eth_class, "eth");

int pbl_eth_dev_init(const struct pbl_device *dev) {
  return 0;
}

static const struct pbl_eth_ops s_eth_ops = {.caps = PBL_ETH_CAP_TX_CSUM};
static const uint8_t s_eth_addr[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};

PBL_ETH_STATE_DEFINE(s_eth);
static const struct pbl_eth s_eth =
    PBL_ETH_INIT(s_eth, "eth", nullptr, &s_eth_ops, nullptr, s_eth_addr);
PBL_DEVICE_REGISTER(s_eth, &s_eth.dev);

void pbl_eth_set_callbacks(const struct pbl_eth *eth, const struct pbl_eth_callbacks *cb,
                           void *arg) {
  pbl_test_assert_ptr_eq(eth, &s_eth);
  s_cb = cb;
  s_cb_arg = arg;
}

int pbl_eth_start(const struct pbl_eth *eth) {
  return s_start_ret;
}

void pbl_eth_get_addr(const struct pbl_eth *eth, uint8_t addr[PBL_ETH_ADDR_LEN]) {
  memcpy(addr, eth->addr, PBL_ETH_ADDR_LEN);
}

uint32_t pbl_eth_get_caps(const struct pbl_eth *eth) {
  return eth->ops->caps;
}

int pbl_eth_send(const struct pbl_eth *eth, const struct pbl_eth_buf *bufs, size_t num_bufs,
                 uint32_t flags) {
  size_t len = 0U;

  pbl_test_assert_ptr_eq(eth, &s_eth);
  if (s_send_ret != 0) {
    return s_send_ret;
  }
  pbl_test_assert(s_num_tx < MAX_TX);
  for (size_t i = 0U; i < num_bufs; i++) {
    memcpy(&s_tx[s_num_tx][len], bufs[i].data, bufs[i].len);
    len += bufs[i].len;
  }
  s_tx_len[s_num_tx] = len;
  s_tx_flags[s_num_tx] = flags;
  s_num_tx++;

  return 0;
}

int pbl_eth_recv(const struct pbl_eth *eth, void *buf, size_t len) {
  int n;

  s_num_recv++;
  if (s_rx_head == s_rx_tail) {
    return -EAGAIN;
  }
  n = s_rx_len[s_rx_head];
  if (n > 0) {
    pbl_test_assert((size_t)n <= len);
    memcpy(buf, s_rx[s_rx_head], (size_t)n);
  }
  s_rx_head++;

  return n;
}

int pbl_eth_set_filter(const struct pbl_eth *eth, uint32_t flags,
                       const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast) {
  s_num_filter++;

  return s_filter_ret;
}

// Queues a frame for the controller to receive, or an error for a negative @p len
static void prv_rx_frame(const void *frame, int len) {
  pbl_test_assert(s_rx_tail < MAX_RX);
  if (len > 0) {
    memcpy(s_rx[s_rx_tail], frame, (size_t)len);
  }
  s_rx_len[s_rx_tail++] = len;
}

// The controller says frames came, and the network thread takes them
static void prv_rx_ready(void) {
  s_cb->rx_ready(&s_eth, s_cb_arg);
  (void)prv_run_work();
}

static void prv_link(bool up) {
  s_cb->link_changed(&s_eth, up, s_cb_arg);
  (void)prv_run_work();
}

static size_t prv_eth_hdr(uint8_t *f, const uint8_t *dst, uint16_t type) {
  memcpy(f, dst, 6);
  memcpy(&f[6], s_peer_mac, 6);
  pbl_put_be16(type, &f[12]);

  return ETH_LEN;
}

// An ARP request of the peer for @p target
static int prv_arp_request(uint8_t *f, const struct pbl_net_ipv4_addr *target) {
  size_t n = prv_eth_hdr(f, s_bcast_mac, PBL_NET__ETHERTYPE_ARP);
  uint8_t *p = &f[n];

  pbl_put_be16(1U, &p[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &p[2]);
  p[4] = 6U;
  p[5] = 4U;
  pbl_put_be16(1U, &p[6]);
  memcpy(&p[8], s_peer_mac, 6);
  memcpy(&p[14], s_peer_ip.b, 4);
  memset(&p[18], 0, 6);
  memcpy(&p[24], target->b, 4);

  return (int)(n + 28U);
}

static struct pbl_net_event_sub s_sub;
static struct pbl_net_event_sub s_sub2;
static int s_events[2];
static uint32_t s_event_mask[2];

static void prv_on_event(int ifindex, uint32_t events, void *arg) {
  int i = arg == &s_sub ? 0 : 1;

  pbl_test_assert_eq(ifindex, 1);
  s_events[i]++;
  s_event_mask[i] |= events;
}

static int s_pings;
static int s_ping_err;
static uint32_t s_ping_rtt;

static void prv_on_ping(int err, uint32_t rtt_ms, void *arg) {
  pbl_test_assert_ptr_eq(arg, &s_pings);
  s_pings++;
  s_ping_err = err;
  s_ping_rtt = rtt_ms;
}

static const struct pbl_net_ipv4_config s_cfg = {
  .addr = {{192, 168, 1, 10}},
  .prefix_len = 24U,
  .gateway = {{192, 168, 1, 1}},
};

// The first start of the stack goes through what keeps it from starting, and what the API does
// before it has
static void prv_first_start(void) {
  struct pbl_net_if_info info;
  struct pbl_net_ipv4_config cfg;
  struct pbl_net_stats stats;
  struct pbl_net_ipv6_addr a6;

  pbl_test_assert(!pbl_net__lock());
  pbl_test_assert_eq(pbl_net_if_by_name("eth0"), -ENODEV);
  pbl_test_assert_eq(pbl_net_if_next(0), 0);
  pbl_test_assert_eq(pbl_net_if_get_info(1, &info), -ENODEV);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), -ENETDOWN);
  pbl_test_assert_eq(pbl_net_clear_ipv4(1), -ENETDOWN);
  pbl_test_assert_eq(pbl_net_get_ipv4(1, &cfg), -ENODEV);
  pbl_test_assert_eq(pbl_net_get_ipv6(1, &a6, 1U), 0U);
  pbl_test_assert_eq(pbl_net_get_stats(1, &stats), -ENODEV);
  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 8U, PING_MS, prv_on_ping, &s_pings), -ENETDOWN);

  s_rng_fails = true;
  pbl_test_assert_eq(pbl_net_init(), -EIO);
  s_rng_fails = false;

  s_thread_ret = -ENOMEM;
  pbl_test_assert_eq(pbl_net_init(), -ENOMEM);
  s_thread_ret = 0;

  s_start_ret = -ETIMEDOUT;
  pbl_test_assert_eq(pbl_net_init(), -ETIMEDOUT);
  s_start_ret = 0;
  pbl_test_assert(!pbl_net__lock());

  pbl_test_assert_eq(pbl_net_init(), 0);
  pbl_test_assert(s_cb != nullptr);
  pbl_test_assert(prv_scheduled(TICK_MS) != nullptr);
  pbl_test_assert_eq(pbl_net_init(), -EALREADY);

  pbl_test_assert(pbl_net__lock());
  pbl_net__unlock();
}

PBL_TEST_SETUP(net_core) {
  static bool started;

  s_ms = 1000U;
  s_num_tx = 0;
  s_send_ret = 0;
  s_rx_head = 0;
  s_rx_tail = 0;
  s_num_recv = 0;
  s_filter_ret = 0;
  memset(s_events, 0, sizeof(s_events));
  memset(s_event_mask, 0, sizeof(s_event_mask));
  s_pings = 0;

  if (!started) {
    prv_first_start();
    started = true;
  }
  (void)prv_run_work();
  s_num_tx = 0;
}

PBL_TEST_TEARDOWN(net_core) {
  pbl_net_unsubscribe(&s_sub);
  pbl_net_unsubscribe(&s_sub2);
  (void)pbl_net_dhcp_stop(1);
  (void)pbl_net_clear_ipv4(1);
  (void)prv_run_work();
}

PBL_TEST(net_core, interfaces) {
  struct pbl_net_if_info info;

  pbl_test_assert_eq(pbl_net_if_by_name("eth0"), 1);
  pbl_test_assert_eq(pbl_net_if_by_name("eth1"), -ENODEV);
  pbl_test_assert_eq(pbl_net_if_by_name("lo"), 2);
  pbl_test_assert_eq(pbl_net_if_next(0), 1);
  pbl_test_assert_eq(pbl_net_if_next(1), 2);
  pbl_test_assert_eq(pbl_net_if_next(2), 0);
  pbl_test_assert_eq(pbl_net_if_next(-1), 0);

  pbl_test_assert_eq(pbl_net_if_get_info(1, &info), 0);
  pbl_test_assert_str_eq(info.name, "eth0");
  pbl_test_assert_mem_eq(info.mac, s_our_mac, 6);
  pbl_test_assert_eq(info.mtu, 1500U);

  pbl_test_assert_eq(pbl_net_if_set_metric(1, 7U), 0);
  pbl_test_assert_eq(pbl_net_if_get_info(1, &info), 0);
  pbl_test_assert_eq(info.metric, 7U);

  static const int bad[] = {0, 3, -1, 256};
  struct pbl_net_ipv4_config cfg;
  struct pbl_net_stats stats;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(bad); i++) {
    pbl_test_assert_eq(pbl_net_if_get_info(bad[i], &info), -ENODEV);
    pbl_test_assert_eq(pbl_net_if_set_metric(bad[i], 1U), -ENODEV);
    pbl_test_assert_eq(pbl_net_set_ipv4(bad[i], &s_cfg), -ENODEV);
    pbl_test_assert_eq(pbl_net_clear_ipv4(bad[i]), -ENODEV);
    pbl_test_assert_eq(pbl_net_get_ipv4(bad[i], &cfg), -ENODEV);
    pbl_test_assert_eq(pbl_net_dhcp_start(bad[i]), -ENODEV);
    pbl_test_assert_eq(pbl_net_dhcp_stop(bad[i]), -ENODEV);
    pbl_test_assert_eq(pbl_net_get_stats(bad[i], &stats), -ENODEV);
    pbl_test_assert_eq(pbl_net_get_ipv6(bad[i], nullptr, 0U), 0U);
  }
}

PBL_TEST(net_core, loopback) {
  struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = 7U, .ipv4 = {{127, 0, 0, 1}}};
  struct pbl_net_sockaddr any = {.family = PBL_NET_IPV4, .port = 7U};
  struct pbl_net_ipv4_config cfg;
  struct pbl_net_if_info info;
  int server = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  int client = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  uint8_t buf[8];

  pbl_test_assert_eq(pbl_net_if_get_info(2, &info), 0);
  pbl_test_assert_str_eq(info.name, "lo");
  pbl_test_assert(info.link_up);
  pbl_test_assert_eq(pbl_net_get_ipv4(2, &cfg), 0);
  pbl_test_assert_eq(cfg.prefix_len, 8U);

  // Its configuration is not for setting
  pbl_test_assert_eq(pbl_net_set_ipv4(2, &s_cfg), -EOPNOTSUPP);
  pbl_test_assert_eq(pbl_net_clear_ipv4(2), -EOPNOTSUPP);
  pbl_test_assert_eq(pbl_net_dhcp_start(2), -EOPNOTSUPP);
  pbl_test_assert_eq(pbl_net_dhcp_stop(2), -EOPNOTSUPP);

  // What is sent to it is taken on the network thread, and nothing goes out
  pbl_test_assert_eq(pbl_net_bind(server, &any), 0);
  pbl_test_assert_eq(pbl_net_sendto(client, "ping", 4U, &to), 4);
  pbl_test_assert_eq(pbl_net_recvfrom(server, buf, sizeof(buf), nullptr, PBL_NO_WAIT), -EAGAIN);
  pbl_test_assert_ge(prv_run_work(), 1);
  pbl_test_assert_eq(pbl_net_recvfrom(server, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 4);
  pbl_test_assert_mem_eq(buf, "ping", 4);
  pbl_test_assert_eq(s_num_tx, 0);

  // Not ticked as the others are
  fake_work_fire(prv_scheduled(TICK_MS));

  pbl_test_assert_eq(pbl_net_close(server), 0);
  pbl_test_assert_eq(pbl_net_close(client), 0);
}

PBL_TEST(net_core, link_changes) {
  struct pbl_net_if_info info;

  s_sub = (struct pbl_net_event_sub){.cb = prv_on_event, .arg = &s_sub};
  s_sub2 = (struct pbl_net_event_sub){.cb = prv_on_event, .arg = &s_sub2};
  pbl_net_subscribe(&s_sub);
  pbl_net_subscribe(&s_sub2);

  prv_link(true);
  pbl_test_assert_eq(pbl_net_if_get_info(1, &info), 0);
  pbl_test_assert(info.link_up);
  pbl_test_assert_eq(s_events[0], 1);
  pbl_test_assert_eq(s_events[1], 1);
  pbl_test_assert(s_event_mask[0] & PBL_NET_EVENT_LINK);

  // The one unsubscribed hears no more
  pbl_net_unsubscribe(&s_sub2);
  pbl_net_unsubscribe(&s_sub2);
  prv_link(false);
  pbl_test_assert_eq(pbl_net_if_get_info(1, &info), 0);
  pbl_test_assert(!info.link_up);
  pbl_test_assert_eq(s_events[0], 2);
  pbl_test_assert_eq(s_events[1], 1);
}

PBL_TEST(net_core, multicast_filter_failure) {
  int n = s_num_filter;

  s_filter_ret = -EIO;
  prv_link(true);
  // Logged, and the stack goes on
  pbl_test_assert_gt(s_num_filter, n);
  prv_link(false);
}

PBL_TEST(net_core, ipv4_config) {
  struct pbl_net_ipv4_config cfg;
  static const struct pbl_net_ipv4_config bad[] = {
    {.addr = {{192, 168, 1, 10}}, .prefix_len = 0U},
    {.addr = {{192, 168, 1, 10}}, .prefix_len = 31U},
    {.addr = {{0, 1, 2, 3}}, .prefix_len = 8U},
    {.addr = {{127, 0, 0, 2}}, .prefix_len = 8U},
    {.addr = {{224, 0, 0, 1}}, .prefix_len = 8U},
    {.addr = {{240, 0, 0, 1}}, .prefix_len = 8U},
    {.addr = {{192, 168, 1, 0}}, .prefix_len = 24U},
    {.addr = {{192, 168, 1, 255}}, .prefix_len = 24U},
    {.addr = {{192, 168, 1, 10}}, .prefix_len = 24U, .gateway = {{192, 168, 2, 1}}},
    {.addr = {{192, 168, 1, 10}}, .prefix_len = 24U, .gateway = {{192, 168, 1, 10}}},
    {.addr = {{192, 168, 1, 10}}, .prefix_len = 24U, .gateway = {{192, 168, 1, 255}}},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(bad); i++) {
    pbl_test_assert_msg(pbl_net_set_ipv4(1, &bad[i]) == -EINVAL, "case %zu", i);
  }

  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  pbl_test_assert_eq(pbl_net_get_ipv4(1, &cfg), 0);
  pbl_test_assert_mem_eq(cfg.addr.b, s_cfg.addr.b, 4);
  pbl_test_assert_eq(cfg.prefix_len, 24U);
  pbl_test_assert_mem_eq(cfg.gateway.b, s_cfg.gateway.b, 4);

  // Without a gateway, and with a prefix not on a byte boundary
  pbl_test_assert_eq(
      pbl_net_set_ipv4(1,
                       &(struct pbl_net_ipv4_config){.addr = {{10, 1, 2, 3}}, .prefix_len = 19U}),
      0);
  pbl_test_assert_eq(pbl_net_get_ipv4(1, &cfg), 0);
  pbl_test_assert_eq(cfg.prefix_len, 19U);
  pbl_test_assert_mem_eq(cfg.gateway.b, ((uint8_t[]){0, 0, 0, 0}), 4);

  pbl_test_assert_eq(pbl_net_clear_ipv4(1), 0);
  pbl_test_assert_eq(pbl_net_get_ipv4(1, &cfg), -EADDRNOTAVAIL);
}

PBL_TEST(net_core, dhcp) {
  struct pbl_net_ipv4_config cfg;
  const uint8_t *ip;

  prv_link(true);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  s_num_tx = 0;

  // The address set goes, and a DISCOVER is broadcast
  pbl_test_assert_eq(pbl_net_dhcp_start(1), 0);
  pbl_test_assert_eq(pbl_net_get_ipv4(1, &cfg), -EADDRNOTAVAIL);
  for (int i = 0; i < 10 && s_num_tx == 0; i++) {
    s_ms += TICK_MS;
    fake_work_fire(prv_scheduled(TICK_MS));
  }
  pbl_test_assert_ge(s_num_tx, 1);
  ip = &s_tx[s_num_tx - 1][ETH_LEN];
  pbl_test_assert_mem_eq(s_tx[s_num_tx - 1], s_bcast_mac, 6);
  pbl_test_assert_eq(ip[9], PBL_NET__IP_PROTO_UDP);
  pbl_test_assert_eq(pbl_get_be16(&ip[IP4_LEN + 2U]), 67U);

  pbl_test_assert_eq(pbl_net_dhcp_stop(1), 0);
  // Not running: nothing to do
  pbl_test_assert_eq(pbl_net_dhcp_stop(1), 0);
  prv_link(false);
}

PBL_TEST(net_core, ipv6_addresses) {
  struct pbl_net_ipv6_addr a[2];
  size_t n = 0U;

  // None while the link is down
  pbl_test_assert_eq(pbl_net_get_ipv6(1, a, PBL_ARRAY_SIZE(a)), 0U);

  // The link-local one once checked
  prv_link(true);
  for (int i = 0; i < 10 && n == 0U; i++) {
    struct pbl_delayed_work *tick = prv_scheduled(TICK_MS);

    pbl_test_assert(tick != nullptr);
    s_ms += TICK_MS;
    fake_work_fire(tick);
    (void)prv_run_work();
    n = pbl_net_get_ipv6(1, a, PBL_ARRAY_SIZE(a));
  }
  pbl_test_assert_eq(n, 1U);
  pbl_test_assert_eq(a[0].b[0], 0xFEU);
  pbl_test_assert_eq(a[0].b[1], 0x80U);
  pbl_test_assert_eq(pbl_net_get_ipv6(1, a, 0U), 0U);
  prv_link(false);
}

PBL_TEST(net_core, receive) {
  uint8_t f[64];
  struct pbl_net_stats before;
  struct pbl_net_stats after;

  prv_link(true);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  pbl_test_assert_eq(pbl_net_get_stats(1, &before), 0);
  s_num_tx = 0;

  // A frame too long for a buffer is dropped by the controller, the next one taken
  prv_rx_frame(nullptr, -EMSGSIZE);
  prv_rx_frame(f, prv_arp_request(f, &s_our_ip));
  prv_rx_ready();

  pbl_test_assert_eq(s_num_recv, 3);
  // Answered: the ARP reply, with no offload asked
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][ETH_LEN + 6U]), 2U);
  pbl_test_assert_eq(s_tx_flags[0], 0U);
  pbl_test_assert_eq(pbl_net_get_stats(1, &after), 0);
  pbl_test_assert_eq(after.rx_dropped, before.rx_dropped);
  prv_link(false);
}

PBL_TEST(net_core, receive_in_turns) {
  static const uint8_t junk[10] = {0};
  struct pbl_net_stats before;
  struct pbl_net_stats after;

  pbl_test_assert_eq(pbl_net_get_stats(1, &before), 0);
  for (int i = 0; i < 20; i++) {
    prv_rx_frame(junk, sizeof(junk));
  }

  // Sixteen at a time, the work submitted again for the rest
  s_cb->rx_ready(&s_eth, s_cb_arg);
  pbl_test_assert_eq(prv_run_work(), 2);
  pbl_test_assert_eq(s_num_recv, 21);
  pbl_test_assert_eq(pbl_net_get_stats(1, &after), 0);
  pbl_test_assert_eq(after.rx_dropped - before.rx_dropped, 20U);
}

PBL_TEST(net_core, receive_without_buffers) {
  struct pbl_net__buf *bufs[CONFIG_NET_BUF_RX_COUNT];
  struct pbl_net_stats before;
  struct pbl_net_stats after;
  uint8_t f[64];

  pbl_test_assert_eq(pbl_net_get_stats(1, &before), 0);
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(bufs); i++) {
    bufs[i] = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
    pbl_test_assert(bufs[i] != nullptr);
  }

  // Read and dropped, so that the controller keeps receiving
  prv_rx_frame(f, prv_arp_request(f, &s_our_ip));
  prv_rx_frame(f, prv_arp_request(f, &s_our_ip));
  prv_rx_ready();
  pbl_test_assert_eq(s_num_recv, 3);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net_get_stats(1, &after), 0);
  pbl_test_assert_eq(after.rx_dropped - before.rx_dropped, 2U);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(bufs); i++) {
    pbl_net__buf_free(bufs[i]);
  }
}

PBL_TEST(net_core, send_errors) {
  uint8_t f[64];
  struct pbl_net_stats before;
  struct pbl_net_stats after;

  prv_link(true);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  pbl_test_assert_eq(pbl_net_get_stats(1, &before), 0);

  s_send_ret = -ENOBUFS;
  prv_rx_frame(f, prv_arp_request(f, &s_our_ip));
  prv_rx_ready();
  pbl_test_assert_eq(pbl_net_get_stats(1, &after), 0);
  pbl_test_assert_eq(after.tx_dropped - before.tx_dropped, 1U);
  s_send_ret = 0;
  prv_link(false);
}

// The echo reply of the peer to the request sent last
static void prv_echo_reply(void) {
  const uint8_t *req = &s_tx[s_num_tx - 1][ETH_LEN];
  size_t icmp_len = pbl_get_be16(&req[2]) - IP4_LEN;
  uint8_t f[128];
  uint8_t *ip = &f[prv_eth_hdr(f, s_our_mac, PBL_NET__ETHERTYPE_IPV4)];
  uint8_t *icmp = &ip[IP4_LEN];

  pbl_test_assert_eq(req[9], PBL_NET__IP_PROTO_ICMP);
  pbl_test_assert_eq(req[IP4_LEN], 8U);
  memset(ip, 0, IP4_LEN);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + icmp_len), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_ICMP;
  memcpy(&ip[12], s_peer_ip.b, 4);
  memcpy(&ip[16], s_our_ip.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  memcpy(icmp, &req[IP4_LEN], icmp_len);
  icmp[0] = 0U;
  pbl_put_be16(0U, &icmp[2]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, icmp_len)), &icmp[2]);

  prv_rx_frame(f, (int)(ETH_LEN + IP4_LEN + icmp_len));
  prv_rx_ready();
}

PBL_TEST(net_core, ping) {
  uint8_t f[64];

  prv_link(true);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  // The peer makes itself known
  prv_rx_frame(f, prv_arp_request(f, &s_our_ip));
  prv_rx_ready();
  s_num_tx = 0;

  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 8U, PING_MS, prv_on_ping, &s_pings), 0);
  pbl_test_assert_eq(s_num_tx, 1);
  // Its checksum left to the controller
  pbl_test_assert_eq(s_tx_flags[0], PBL_ETH_TX_CSUM);
  pbl_test_assert(prv_scheduled(PING_MS) != nullptr);
  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 8U, PING_MS, prv_on_ping, &s_pings), -EBUSY);

  s_ms += 25U;
  prv_echo_reply();
  pbl_test_assert_eq(s_pings, 1);
  pbl_test_assert_eq(s_ping_err, 0);
  pbl_test_assert_eq(s_ping_rtt, 25U);
  pbl_test_assert(prv_scheduled(PING_MS) == nullptr);

  // No reply in time
  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 8U, PING_MS, prv_on_ping, &s_pings), 0);
  fake_work_fire(prv_scheduled(PING_MS));
  pbl_test_assert_eq(s_pings, 2);
  pbl_test_assert_eq(s_ping_err, -ETIMEDOUT);

  // Too long to send: no callback
  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 2000U, PING_MS, prv_on_ping, &s_pings),
                     -EMSGSIZE);
  pbl_test_assert(prv_scheduled(PING_MS) == nullptr);
  prv_link(false);
}

PBL_TEST(net_core, ping_without_route) {
  static const struct pbl_net_ipv6_addr global = {{0x20, 0x01, 0x0d, 0xb8, [15] = 1}};

  pbl_test_assert_eq(
      pbl_net_set_ipv4(
          1, &(struct pbl_net_ipv4_config){.addr = {{192, 168, 1, 10}}, .prefix_len = 24U}),
      0);
  // Off the network, without a gateway: the error of sending it
  pbl_test_assert_eq(pbl_net_ping_ipv4(&(struct pbl_net_ipv4_addr){{10, 0, 0, 1}}, 8U, PING_MS,
                                       prv_on_ping, &s_pings),
                     -ENETUNREACH);
  // No interface has a route
  pbl_test_assert(prv_scheduled(PING_MS) == nullptr);
  pbl_test_assert_eq(pbl_net_ping_ipv6(&global, 8U, PING_MS, prv_on_ping, &s_pings),
                     -EADDRNOTAVAIL);
  pbl_test_assert_eq(s_pings, 0);
}

PBL_TEST(net_core, timers) {
  struct pbl_delayed_work *tick = prv_scheduled(TICK_MS);
  struct pbl_delayed_work *tcp;
  int s;

  // The periodic tick runs again
  pbl_test_assert(tick != nullptr);
  fake_work_fire(tick);
  pbl_test_assert(prv_scheduled(TICK_MS) == tick);

  // The TCP timers, once kicked, until nothing needs them
  pbl_net__tcp_kick();
  tcp = prv_scheduled(TCP_MS);
  pbl_test_assert(tcp != nullptr);
  pbl_net__tcp_kick();
  fake_work_fire(tcp);
  pbl_test_assert(prv_scheduled(TCP_MS) == nullptr);

  // A connection being opened keeps them running
  prv_link(true);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(
      pbl_net_connect(
          s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 80U, .ipv4 = s_peer_ip},
          PBL_NO_WAIT),
      -EINPROGRESS);
  tcp = prv_scheduled(TCP_MS);
  pbl_test_assert(tcp != nullptr);
  fake_work_fire(tcp);
  pbl_test_assert(prv_scheduled(TCP_MS) == tcp);
  pbl_test_assert_eq(pbl_net_close(s), 0);
  prv_link(false);
}

static int s_next_pings;

static void prv_next_ping_done(int err, uint32_t rtt_ms, void *arg) {
  s_next_pings++;
}

static void prv_ping_again(int err, uint32_t rtt_ms, void *arg) {
  pbl_test_assert_eq(err, 0);
  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 8U, PING_MS, prv_next_ping_done, nullptr), 0);
}

PBL_TEST(net_core, ping_reply_as_the_time_is_up) {
  uint8_t f[128];
  struct pbl_work *rx;
  size_t n;

  prv_link(true);
  pbl_test_assert_eq(pbl_net_set_ipv4(1, &s_cfg), 0);
  prv_rx_frame(f, prv_arp_request(f, &s_our_ip));
  prv_rx_ready();
  s_num_tx = 0;
  s_next_pings = 0;
  pbl_test_assert_eq(pbl_net_ping_ipv4(&s_peer_ip, 8U, PING_MS, prv_ping_again, nullptr), 0);

  // The request turned into its reply
  n = s_tx_len[0];
  pbl_test_assert(n <= sizeof(f));
  memcpy(f, s_tx[0], n);
  memcpy(f, s_our_mac, 6);
  memcpy(&f[6], s_peer_mac, 6);
  memcpy(&f[26], s_peer_ip.b, 4);
  memcpy(&f[30], s_our_ip.b, 4);
  pbl_put_be16(0U, &f[24]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[14], IP4_LEN)), &f[24]);
  f[34] = 0U;
  pbl_put_be16(0U, &f[36]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[34], n - 34U)), &f[36]);
  (void)prv_run_work();
  prv_rx_frame(f, (int)n);

  // The reply is taken, and the time is up before its work runs
  s_cb->rx_ready(&s_eth, s_cb_arg);
  pbl_test_assert_eq(s_num_work, 1);
  rx = s_work[0];
  s_num_work = 0;
  rx->fn(rx);
  pbl_test_assert_eq(s_num_work, 1);
  fake_work_fire(prv_scheduled(PING_MS));

  // The next ping, sent from the callback, still waits for its own
  (void)prv_run_work();
  pbl_test_assert_eq(s_next_pings, 0);
  fake_work_fire(prv_scheduled(PING_MS));
  pbl_test_assert_eq(s_next_pings, 1);
}
