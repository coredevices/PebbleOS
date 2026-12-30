/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"

#include <pbl/kernel/sem.h>
#include <pbl/net/dns.h>
#include <pbl/net/socket.h>

#define ID 0x1234U

static uint8_t s_qname[PBL_NET__DNS_NAME_MAX];
static size_t s_qname_len;

static uint64_t s_ticks;
// Datagrams that are no answer, one received every 1.5 s waited
static int s_junk;

uint64_t pbl_uptime_ticks(void) {
  return s_ticks;
}

int pbl_sem_take(struct pbl_sem *sem, pbl_timeout_t timeout) {
  static const struct pbl_net__ipv4_info ip = {
    .src = {{192, 168, 1, 1}},
    .dst = {{192, 168, 1, 10}},
    .to_us = true
  };
  struct pbl_net__buf *b;
  uint8_t *p;

  if (s_junk == 0 || timeout.ticks < PBL_MSEC(1500).ticks) {
    s_ticks += timeout.ticks;
    return -ETIMEDOUT;
  }

  s_junk--;
  s_ticks += PBL_MSEC(1500).ticks;
  b = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
  p = pbl_net__buf_put(b, 9U);
  memset(p, 0, 9);
  pbl_put_be16(53U, &p[0]);
  pbl_put_be16(pbl_net__socks[0].local.port, &p[2]);
  pbl_put_be16(9U, &p[4]);
  pbl_net__udp4_input(&s_nif, b, &ip);

  return 0;
}

// A response: header, the question, then answers appended with prv_rr()
static size_t prv_response(uint8_t *m, uint16_t flags, uint16_t ancount, uint16_t qtype) {
  memset(m, 0, 12);
  pbl_put_be16(ID, &m[0]);
  pbl_put_be16(flags, &m[2]);
  pbl_put_be16(1U, &m[4]);
  pbl_put_be16(ancount, &m[6]);
  memcpy(&m[12], s_qname, s_qname_len);
  pbl_put_be16(qtype, &m[12 + s_qname_len]);
  pbl_put_be16(1U, &m[14 + s_qname_len]);

  return 16U + s_qname_len;
}

static size_t prv_rr(uint8_t *m, size_t n, const uint8_t *name, size_t name_len, uint16_t type,
                     uint32_t ttl, const void *rdata, uint16_t rdlen) {
  memcpy(&m[n], name, name_len);
  n += name_len;
  pbl_put_be16(type, &m[n]);
  pbl_put_be16(1U, &m[n + 2]);
  pbl_put_be32(ttl, &m[n + 4]);
  pbl_put_be16(rdlen, &m[n + 8]);
  memcpy(&m[n + 10], rdata, rdlen);

  return n + 10U + rdlen;
}

static int prv_parse(const uint8_t *m, size_t len, uint16_t qtype, struct pbl_net_sockaddr *addrs,
                     uint32_t *ttl) {
  return pbl_net__dns_parse(m, len, ID, s_qname, s_qname_len, qtype, addrs, 4, ttl);
}

// A pointer to the question's name
static const uint8_t s_ptr_q[] = {0xC0, 12};

PBL_TEST_SETUP(net_dns) {
  net_test_setup();
  pbl_net__dns_reset();
  s_qname_len = (size_t)pbl_net__dns_encode_name("www.Example.com", s_qname);
  s_junk = 0;
}

PBL_TEST(net_dns, names_encoded) {
  uint8_t out[PBL_NET__DNS_NAME_MAX];
  char long_label[70];
  char long_name[300];

  pbl_test_assert_eq(pbl_net__dns_encode_name("A.b", out), 5);
  pbl_test_assert(memcmp(out, "\1a\1b\0", 5) == 0);
  pbl_test_assert_eq(pbl_net__dns_encode_name("a.b.", out), 5);
  pbl_test_assert_eq(pbl_net__dns_encode_name("", out), -EINVAL);
  pbl_test_assert_eq(pbl_net__dns_encode_name(".", out), -EINVAL);
  pbl_test_assert_eq(pbl_net__dns_encode_name("a..b", out), -EINVAL);
  pbl_test_assert_eq(pbl_net__dns_encode_name(".a", out), -EINVAL);

  memset(long_label, 'x', 64);
  long_label[64] = '\0';
  pbl_test_assert_eq(pbl_net__dns_encode_name(long_label, out), -EINVAL);
  long_label[63] = '\0';
  pbl_test_assert_eq(pbl_net__dns_encode_name(long_label, out), 65);

  for (size_t i = 0; i < 254; i++) {
    long_name[i] = i % 2 == 0 ? 'a' : '.';
  }
  long_name[253] = '\0';
  pbl_test_assert_eq(pbl_net__dns_encode_name(long_name, out), 255);
  long_name[253] = 'a';
  long_name[254] = '\0';
  pbl_test_assert_eq(pbl_net__dns_encode_name(long_name, out), -EINVAL);
}

PBL_TEST(net_dns, address_records) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl = 0;
  size_t n = prv_response(m, 0x8180, 2, PBL_NET__DNS_TYPE_A);

  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01", 4);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 100000, "\x0A\x00\x00\x02", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 2);
  pbl_test_assert_eq(a[0].family, PBL_NET_IPV4);
  pbl_test_assert(memcmp(a[1].ipv4.b, "\x0A\x00\x00\x02", 4) == 0);
  pbl_test_assert_eq(ttl, 300);

  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_AAAA);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_AAAA, 100000,
             "\x20\x01\x0d\xb8\0\0\0\0\0\0\0\0\0\0\0\1", 16);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_AAAA, a, &ttl), 1);
  pbl_test_assert_eq(a[0].family, PBL_NET_IPV6);
  // Capped
  pbl_test_assert_eq(ttl, 3600);

  // With the top bit set: 0, not kept
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 0x80000000U, "\x0A\x00\x00\x01", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
  pbl_test_assert_eq(ttl, 0);
}

PBL_TEST(net_dns, not_the_answer) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n;

  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01", 4);

  pbl_test_assert_eq(
      pbl_net__dns_parse(m, n, ID + 1, s_qname, s_qname_len, PBL_NET__DNS_TYPE_A, a, 4, &ttl),
      -EBADMSG);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_AAAA, a, &ttl), -EBADMSG);

  // A query, truncated, or two questions
  m[2] = 0x01;
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[2] = 0x83;
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[2] = 0x81;
  m[5] = 2;
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[5] = 1;

  // Another name in the question
  m[13] = 'x';
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[13] = 'w';

  // Cut short
  pbl_test_assert_eq(prv_parse(m, n - 1, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
}

PBL_TEST(net_dns, errors) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n;

  n = prv_response(m, 0x8183, 0, PBL_NET__DNS_TYPE_A);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -ENOENT);
  n = prv_response(m, 0x8182, 0, PBL_NET__DNS_TYPE_A);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EAGAIN);
  n = prv_response(m, 0x8180, 0, PBL_NET__DNS_TYPE_A);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -ENOENT);

  // Records of other names, of the wrong length, or running past the end
  n = prv_response(m, 0x8180, 2, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, (const uint8_t *)"\1x\0", 3, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01", 4);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01\x02", 5);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -ENOENT);
  pbl_put_be16(200, &m[n - 7]);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
}

PBL_TEST(net_dns, aliases_followed) {
  static const uint8_t alias[] = {5, 'a', 'l', 'i', 'a', 's', 0xC0, 16};
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n = prv_response(m, 0x8180, 3, PBL_NET__DNS_TYPE_A);
  size_t alias_at;

  // www.example.com CNAME alias.example.com, then an address of each: only the alias' counts
  n = prv_rr(m, n, s_ptr_q, 2, 5, 60, alias, sizeof(alias));
  alias_at = n - sizeof(alias);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x09", 4);
  n = prv_rr(m, n, (const uint8_t[]){0xC0, (uint8_t)alias_at}, 2, PBL_NET__DNS_TYPE_A, 300,
             "\x0A\x00\x00\x07", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
  pbl_test_assert(memcmp(a[0].ipv4.b, "\x0A\x00\x00\x07", 4) == 0);
  pbl_test_assert_eq(ttl, 60);
}

PBL_TEST(net_dns, pointers_point_back) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n, at;

  // Forward, onto itself
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  at = n;
  n = prv_rr(m, n, (const uint8_t[]){0xC0, (uint8_t)(at + 4)}, 2, PBL_NET__DNS_TYPE_A, 1,
             "\0\0\0\0", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[at + 1] = (uint8_t)at;
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);

  // A chain of pointers back, longer than allowed
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  at = n;
  m[n++] = 0xC0;
  m[n++] = 12;
  for (int i = 0; i < 20; i++) {
    m[n] = 0xC0;
    m[n + 1] = (uint8_t)(n - 2);
    n += 2;
  }
  n = prv_rr(m, n - 2, &m[n - 2], 2, PBL_NET__DNS_TYPE_A, 1, "\0\0\0\0", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);

  // A label of the reserved types
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, (const uint8_t[]){0x40, 0}, 2, PBL_NET__DNS_TYPE_A, 1, "\0\0\0\0", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
}

PBL_TEST(net_dns, servers_in_order) {
  const struct pbl_net_sockaddr dhcp = {.family = PBL_NET_IPV4, .ipv4 = {{10, 0, 0, 1}}};
  const struct pbl_net_sockaddr stat = {.family = PBL_NET_IPV4, .ipv4 = {{10, 0, 0, 2}}};
  const struct pbl_net_sockaddr ra = {.family = PBL_NET_IPV6, .ipv6 = {{0x20, 0x01}}};
  struct pbl_net_sockaddr out[4];

  pbl_net__dns_set_servers(&s_nif, PBL_NET__DNS_RDNSS, &ra, 1, 10);
  pbl_net__dns_set_servers(&s_nif, PBL_NET__DNS_DHCP, &dhcp, 1, UINT32_MAX);
  pbl_test_assert_eq(pbl_net_set_dns(&stat, 1), 0);

  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 3);
  pbl_test_assert(memcmp(out[0].ipv4.b, stat.ipv4.b, 4) == 0);
  pbl_test_assert(memcmp(out[1].ipv4.b, dhcp.ipv4.b, 4) == 0);
  pbl_test_assert_eq(out[2].family, PBL_NET_IPV6);
  pbl_test_assert_eq(out[2].port, 53U);

  // Past its lifetime, a server is not used
  s_now_ms += 11000U;
  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 2);

  pbl_test_assert_eq(pbl_net_set_dns(nullptr, 0), 0);
  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 1);
}

PBL_TEST(net_dns, resolve_checks) {
  struct pbl_net_sockaddr a[2];

  pbl_test_assert_eq(pbl_net_resolve("a..b", PBL_NET_IPV4, a, 2, PBL_NO_WAIT), -EINVAL);
  pbl_test_assert_eq(pbl_net_resolve("a.b", (enum pbl_net_family)7, a, 2, PBL_NO_WAIT), -EINVAL);
  pbl_test_assert_eq(pbl_net_resolve("a.b", PBL_NET_IPV4, a, 2, PBL_NO_WAIT), -ENETUNREACH);
}

PBL_TEST(net_dns, longest_name) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[600];
  char name[254];
  uint32_t ttl;
  size_t n;

  for (size_t i = 0; i < 253; i++) {
    name[i] = i % 64 == 63 ? '.' : 'a';
  }
  name[253] = '\0';
  s_qname_len = (size_t)pbl_net__dns_encode_name(name, s_qname);
  pbl_test_assert_eq(s_qname_len, PBL_NET__DNS_NAME_MAX);

  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 60, "\1\2\3\4", 4);
  pbl_test_assert_eq(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
}

PBL_TEST(net_dns, timeout_over_other_datagrams) {
  static const struct pbl_net_sockaddr server = {
    .family = PBL_NET_IPV4,
    .ipv4 = {{192, 168, 1, 1}},
  };
  struct pbl_net_sockaddr a[2];
  uint64_t start = s_ticks;

  pbl_net__udp_reset();
  pbl_net__sock_reset();
  pbl_net__arp_reset(&s_nif);
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = (struct pbl_net_ipv4_addr){{192, 168, 1, 10}};
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  pbl_test_assert_eq(pbl_net_set_dns(&server, 1), 0);

  s_junk = 40;
  pbl_test_assert_eq(pbl_net_resolve("a.b", PBL_NET_IPV4, a, 2, PBL_SEC(5)), -ETIMEDOUT);
  pbl_test_assert(s_junk < 40);
  pbl_test_assert(s_ticks - start <= PBL_SEC(5).ticks);
}
