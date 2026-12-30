/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>

// The DNS response parser and the name encoder on whatever comes. The response is the input
// itself, its ID and question type taken from it, so that the fuzzer gets past them; what the
// parser gives back must be within what it was asked for.

// A finding: what failed, then a crash for the fuzzer to keep the input
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
      abort();                                                                 \
    }                                                                          \
  } while (0)

#define MAX_ADDRS 4U

[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  abort();
}

// What the resolver needs, which the parser does not: nothing works here
uint64_t pbl_net__now_ms(void) {
  return 0U;
}

uint64_t pbl_uptime_ticks(void) {
  return 0U;
}

pbl_tick_t pbl_ms_to_ticks(uint32_t ms) {
  return ms;
}

struct pbl_net__if pbl_net__ifs[CONFIG_NET_IFACES];

bool pbl_net__lock(void) {
  return false;
}

void pbl_net__unlock(void) {
}

int pbl_net__random_u32(uint32_t *v) {
  return -ENOSYS;
}

bool pbl_net__ipv6_eq(const struct pbl_net_ipv6_addr *a, const struct pbl_net_ipv6_addr *b) {
  return false;
}

bool pbl_net__ipv6_is_link_local(const struct pbl_net_ipv6_addr *a) {
  return false;
}

int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type) {
  return -ENOSYS;
}

int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr, pbl_timeout_t timeout) {
  return -ENOSYS;
}

int pbl_net_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  return -ENOSYS;
}

int pbl_net_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  return -ENOSYS;
}

int pbl_net_close(int s) {
  return -ENOSYS;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const char qname_str[] = "www.example.com";
  uint8_t qname[PBL_NET__DNS_NAME_MAX];
  struct pbl_net_sockaddr addrs[MAX_ADDRS];
  char name[PBL_NET__DNS_NAME_MAX + 2U];
  uint32_t ttl = UINT32_MAX;
  uint16_t qtype;
  int qname_len, ret;

  qname_len = pbl_net__dns_encode_name(qname_str, qname);
  CHECK(qname_len == (int)sizeof(qname_str) + 1);

  if (size < 4U) {
    return 0;
  }

  qtype = (data[3] & 1U) != 0U ? PBL_NET__DNS_TYPE_AAAA : PBL_NET__DNS_TYPE_A;
  ret = pbl_net__dns_parse(data, size, pbl_get_be16(data), qname, (size_t)qname_len, qtype, addrs,
                           MAX_ADDRS, &ttl);
  CHECK(ret == -EBADMSG || ret == -ENOENT || ret == -EAGAIN || (ret > 0 && ret <= (int)MAX_ADDRS));
  if (ret > 0) {
    CHECK(ttl <= 3600U);
    for (int i = 0; i < ret; i++) {
      CHECK(addrs[i].family == (qtype == PBL_NET__DNS_TYPE_A ? PBL_NET_IPV4 : PBL_NET_IPV6));
    }
  }

  // The input as a name: an encoding is a run of labels that ends
  memcpy(name, data, size < sizeof(name) - 1U ? size : sizeof(name) - 1U);
  name[size < sizeof(name) - 1U ? size : sizeof(name) - 1U] = '\0';
  ret = pbl_net__dns_encode_name(name, qname);
  if (ret > 0) {
    size_t pos = 0U;

    CHECK((size_t)ret <= PBL_NET__DNS_NAME_MAX);
    while (qname[pos] != 0U) {
      CHECK(qname[pos] <= 63U);
      pos += 1U + qname[pos];
      CHECK(pos < (size_t)ret);
    }
    CHECK(pos + 1U == (size_t)ret);
  } else {
    CHECK(ret == -EINVAL);
  }

  return 0;
}
