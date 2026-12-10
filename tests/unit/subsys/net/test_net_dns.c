/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"

#include <pbl/net/dns.h>

#define ID 0x1234U

static uint8_t s_qname[PBL_NET__DNS_NAME_MAX];
static size_t s_qname_len;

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

void test_net_dns__initialize(void) {
  net_test_setup();
  pbl_net__dns_reset();
  s_qname_len = (size_t)pbl_net__dns_encode_name("www.Example.com", s_qname);
}

void test_net_dns__names_encoded(void) {
  uint8_t out[PBL_NET__DNS_NAME_MAX];
  char long_label[70];
  char long_name[300];

  cl_assert_equal_i(pbl_net__dns_encode_name("A.b", out), 5);
  cl_assert(memcmp(out, "\1a\1b\0", 5) == 0);
  cl_assert_equal_i(pbl_net__dns_encode_name("a.b.", out), 5);
  cl_assert_equal_i(pbl_net__dns_encode_name("", out), -EINVAL);
  cl_assert_equal_i(pbl_net__dns_encode_name(".", out), -EINVAL);
  cl_assert_equal_i(pbl_net__dns_encode_name("a..b", out), -EINVAL);
  cl_assert_equal_i(pbl_net__dns_encode_name(".a", out), -EINVAL);

  memset(long_label, 'x', 64);
  long_label[64] = '\0';
  cl_assert_equal_i(pbl_net__dns_encode_name(long_label, out), -EINVAL);
  long_label[63] = '\0';
  cl_assert_equal_i(pbl_net__dns_encode_name(long_label, out), 65);

  for (size_t i = 0; i < 254; i++) {
    long_name[i] = i % 2 == 0 ? 'a' : '.';
  }
  long_name[253] = '\0';
  cl_assert_equal_i(pbl_net__dns_encode_name(long_name, out), 255);
  long_name[253] = 'a';
  long_name[254] = '\0';
  cl_assert_equal_i(pbl_net__dns_encode_name(long_name, out), -EINVAL);
}

void test_net_dns__address_records(void) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl = 0;
  size_t n = prv_response(m, 0x8180, 2, PBL_NET__DNS_TYPE_A);

  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01", 4);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 100000, "\x0A\x00\x00\x02", 4);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 2);
  cl_assert_equal_i(a[0].family, PBL_NET_IPV4);
  cl_assert(memcmp(a[1].ipv4.b, "\x0A\x00\x00\x02", 4) == 0);
  cl_assert_equal_i(ttl, 300);

  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_AAAA);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_AAAA, 100000,
             "\x20\x01\x0d\xb8\0\0\0\0\0\0\0\0\0\0\0\1", 16);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_AAAA, a, &ttl), 1);
  cl_assert_equal_i(a[0].family, PBL_NET_IPV6);
  // Capped
  cl_assert_equal_i(ttl, 3600);

  // With the top bit set: 0, not kept
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 0x80000000U, "\x0A\x00\x00\x01", 4);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
  cl_assert_equal_i(ttl, 0);
}

void test_net_dns__not_the_answer(void) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n;

  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01", 4);

  cl_assert_equal_i(
      pbl_net__dns_parse(m, n, ID + 1, s_qname, s_qname_len, PBL_NET__DNS_TYPE_A, a, 4, &ttl),
      -EBADMSG);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_AAAA, a, &ttl), -EBADMSG);

  // A query, truncated, or two questions
  m[2] = 0x01;
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[2] = 0x83;
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[2] = 0x81;
  m[5] = 2;
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[5] = 1;

  // Another name in the question
  m[13] = 'x';
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[13] = 'w';

  // Cut short
  cl_assert_equal_i(prv_parse(m, n - 1, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
}

void test_net_dns__errors(void) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n;

  n = prv_response(m, 0x8183, 0, PBL_NET__DNS_TYPE_A);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -ENOENT);
  n = prv_response(m, 0x8182, 0, PBL_NET__DNS_TYPE_A);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EAGAIN);
  n = prv_response(m, 0x8180, 0, PBL_NET__DNS_TYPE_A);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -ENOENT);

  // Records of other names, of the wrong length, or running past the end
  n = prv_response(m, 0x8180, 2, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, (const uint8_t *)"\1x\0", 3, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01", 4);
  n = prv_rr(m, n, s_ptr_q, 2, PBL_NET__DNS_TYPE_A, 300, "\x0A\x00\x00\x01\x02", 5);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -ENOENT);
  pbl_put_be16(200, &m[n - 7]);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
}

void test_net_dns__aliases_followed(void) {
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
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), 1);
  cl_assert(memcmp(a[0].ipv4.b, "\x0A\x00\x00\x07", 4) == 0);
  cl_assert_equal_i(ttl, 60);
}

void test_net_dns__pointers_point_back(void) {
  struct pbl_net_sockaddr a[4];
  uint8_t m[512];
  uint32_t ttl;
  size_t n, at;

  // Forward, onto itself
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  at = n;
  n = prv_rr(m, n, (const uint8_t[]){0xC0, (uint8_t)(at + 4)}, 2, PBL_NET__DNS_TYPE_A, 1,
             "\0\0\0\0", 4);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
  m[at + 1] = (uint8_t)at;
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);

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
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);

  // A label of the reserved types
  n = prv_response(m, 0x8180, 1, PBL_NET__DNS_TYPE_A);
  n = prv_rr(m, n, (const uint8_t[]){0x40, 0}, 2, PBL_NET__DNS_TYPE_A, 1, "\0\0\0\0", 4);
  cl_assert_equal_i(prv_parse(m, n, PBL_NET__DNS_TYPE_A, a, &ttl), -EBADMSG);
}

void test_net_dns__servers_in_order(void) {
  const struct pbl_net_sockaddr dhcp = {.family = PBL_NET_IPV4, .ipv4 = {{10, 0, 0, 1}}};
  const struct pbl_net_sockaddr stat = {.family = PBL_NET_IPV4, .ipv4 = {{10, 0, 0, 2}}};
  const struct pbl_net_sockaddr ra = {.family = PBL_NET_IPV6, .ipv6 = {{0x20, 0x01}}};
  struct pbl_net_sockaddr out[4];

  pbl_net__dns_set_servers(&s_nif, PBL_NET__DNS_RDNSS, &ra, 1, 10);
  pbl_net__dns_set_servers(&s_nif, PBL_NET__DNS_DHCP, &dhcp, 1, UINT32_MAX);
  cl_assert_equal_i(pbl_net_set_dns(&stat, 1), 0);

  cl_assert_equal_i(pbl_net_get_dns(out, 4), 3);
  cl_assert(memcmp(out[0].ipv4.b, stat.ipv4.b, 4) == 0);
  cl_assert(memcmp(out[1].ipv4.b, dhcp.ipv4.b, 4) == 0);
  cl_assert_equal_i(out[2].family, PBL_NET_IPV6);
  cl_assert_equal_i(out[2].port, 53U);

  // Past its lifetime, a server is not used
  s_now_ms += 11000U;
  cl_assert_equal_i(pbl_net_get_dns(out, 4), 2);

  cl_assert_equal_i(pbl_net_set_dns(nullptr, 0), 0);
  cl_assert_equal_i(pbl_net_get_dns(out, 4), 1);
}

void test_net_dns__resolve_checks(void) {
  struct pbl_net_sockaddr a[2];

  cl_assert_equal_i(pbl_net_resolve("a..b", PBL_NET_IPV4, a, 2, PBL_NO_WAIT), -EINVAL);
  cl_assert_equal_i(pbl_net_resolve("a.b", (enum pbl_net_family)7, a, 2, PBL_NO_WAIT), -EINVAL);
  cl_assert_equal_i(pbl_net_resolve("a.b", PBL_NET_IPV4, a, 2, PBL_NO_WAIT), -ENETUNREACH);
}
