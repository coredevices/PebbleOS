/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/kernel/msgq.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>

#define POLL_MS   100U
#define MAX_ADDRS 8U
#define ECHO_PORT 7U

static const struct pbl_net_ipv4_config s_cfg = {
  .addr = {{192, 0, 2, 2}},
  .prefix_len = 24,
};

// Which socket has datagrams waiting
static PBL_MSGQ_DEFINE(s_ready, sizeof(int), 4);
static int s_socks[2];

static void prv_print_ipv6(const struct pbl_net_ipv6_addr *addrs, size_t n) {
  printf("net: ipv6");
  for (size_t i = 0U; i < n; i++) {
    for (size_t j = 0U; j < sizeof(addrs[i].b); j += 2U) {
      printf("%s%x", j == 0U ? " " : ":", pbl_get_be16(&addrs[i].b[j]));
    }
  }
  printf("\n");
}

static int prv_echo_socket(enum pbl_net_family family, const int *id) {
  int s = pbl_net_socket(family, PBL_NET_DGRAM);
  int ret;

  if (s < 0) {
    return s;
  }

  ret = pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = (uint8_t)family, .port = ECHO_PORT});
  if (ret == 0) {
    ret = pbl_net_set_notify(s, &s_ready, id);
  }

  return ret == 0 ? s : ret;
}

static void prv_echo(int s) {
  static uint8_t buf[1500];
  struct pbl_net_sockaddr from;
  int len;

  while ((len = pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT)) >= 0) {
    (void)pbl_net_sendto(s, buf, (size_t)len, &from);
  }
}

// Up until killed: a UDP echo service on both families, and the IPv6 addresses printed whenever
// they change
int main(void) {
  static const int ids[2] = {0, 1};
  struct pbl_net_ipv6_addr addrs[MAX_ADDRS];
  struct pbl_net_ipv6_addr last[MAX_ADDRS];
  size_t n_last = SIZE_MAX;
  size_t n;
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    printf("net: init failed (%d)\n", ret);
    return ret;
  }

  ret = pbl_net_set_ipv4(&s_cfg);
  if (ret != 0) {
    printf("net: address failed (%d)\n", ret);
    return ret;
  }

  s_socks[0] = prv_echo_socket(PBL_NET_IPV4, &ids[0]);
  s_socks[1] = prv_echo_socket(PBL_NET_IPV6, &ids[1]);
  if (s_socks[0] < 0 || s_socks[1] < 0) {
    printf("net: echo failed (%d, %d)\n", s_socks[0], s_socks[1]);
    return -1;
  }

  printf("net: ipv4 %u.%u.%u.%u/%u\n", s_cfg.addr.b[0], s_cfg.addr.b[1], s_cfg.addr.b[2],
         s_cfg.addr.b[3], s_cfg.prefix_len);

  for (;;) {
    int id;

    if (pbl_msgq_get(&s_ready, &id, PBL_MSEC(POLL_MS)) == 0) {
      prv_echo(s_socks[id]);
    }

    n = pbl_net_get_ipv6(addrs, MAX_ADDRS);
    if (n != n_last || memcmp(addrs, last, n * sizeof(addrs[0])) != 0) {
      prv_print_ipv6(addrs, n);
      memcpy(last, addrs, n * sizeof(addrs[0]));
      n_last = n;
    }
  }
}
