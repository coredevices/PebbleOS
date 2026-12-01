/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/kernel/delay.h>
#include <pbl/net/net.h>
#include <pbl/util/byteorder.h>

#define POLL_MS   100U
#define MAX_ADDRS 8U

static const struct pbl_net_ipv4_config s_cfg = {
  .addr = {{192, 0, 2, 2}},
  .prefix_len = 24,
};

static void prv_print_ipv6(const struct pbl_net_ipv6_addr *addrs, size_t n) {
  printf("net: ipv6");
  for (size_t i = 0U; i < n; i++) {
    for (size_t j = 0U; j < sizeof(addrs[i].b); j += 2U) {
      printf("%s%x", j == 0U ? " " : ":", pbl_get_be16(&addrs[i].b[j]));
    }
  }
  printf("\n");
}

// Up until killed, printing the IPv6 addresses whenever they change
int main(void) {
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

  printf("net: ipv4 %u.%u.%u.%u/%u\n", s_cfg.addr.b[0], s_cfg.addr.b[1], s_cfg.addr.b[2],
         s_cfg.addr.b[3], s_cfg.prefix_len);

  for (;;) {
    n = pbl_net_get_ipv6(addrs, MAX_ADDRS);
    if (n != n_last || memcmp(addrs, last, n * sizeof(addrs[0])) != 0) {
      prv_print_ipv6(addrs, n);
      memcpy(last, addrs, n * sizeof(addrs[0]));
      n_last = n;
    }
    pbl_sleep_ms(POLL_MS);
  }
}
