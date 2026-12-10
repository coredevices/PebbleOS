/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"
#include "cksum.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/rng.h>
#include <pbl/net/net.h>

#include <clar.h>

static int s_rng_ret;
static uint32_t s_rng_next;

const struct pbl_rng *const RNG = nullptr;

int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  uint8_t *out = buf;

  for (size_t i = 0U; i < len; i += sizeof(s_rng_next)) {
    uint32_t word = s_rng_next++;

    memcpy(&out[i], &word, len - i < sizeof(word) ? len - i : sizeof(word));
  }

  return s_rng_ret;
}

void test_net_util__initialize(void) {
  pbl_net__buf_init();
  s_rng_ret = 0;
  s_rng_next = 1U;
}

void test_net_util__pools_are_separate(void) {
  struct pbl_net__buf *rx[4];

  for (int i = 0; i < 4; i++) {
    rx[i] = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
    cl_assert(rx[i] != nullptr);
  }
  cl_assert(pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U) == nullptr);
  cl_assert_equal_i(pbl_net__buf_available(PBL_NET__BUF_TX), 3);
  cl_assert(pbl_net__buf_alloc(PBL_NET__BUF_TX, 0U) != nullptr);

  pbl_net__buf_free(rx[2]);
  cl_assert_equal_i(pbl_net__buf_available(PBL_NET__BUF_RX), 1);
  cl_assert(pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U) == rx[2]);
}

void test_net_util__headroom_out_of_range(void) {
  cl_assert(pbl_net__buf_alloc(PBL_NET__BUF_TX, CONFIG_NET_BUF_SIZE + 1U) == nullptr);
  cl_assert_equal_i(pbl_net__buf_available(PBL_NET__BUF_TX), 3);
}

void test_net_util__push_put_pull_trim_bounds(void) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, 16U);

  cl_assert(pbl_net__buf_put(b, 100U) != nullptr);
  cl_assert(pbl_net__buf_push(b, 16U) == &b->data[0]);
  cl_assert(pbl_net__buf_push(b, 1U) == nullptr);
  cl_assert_equal_i(b->len, 116);

  cl_assert(pbl_net__buf_put(b, CONFIG_NET_BUF_SIZE - 116U) != nullptr);
  cl_assert(pbl_net__buf_put(b, 1U) == nullptr);
  cl_assert_equal_i(b->len, CONFIG_NET_BUF_SIZE);

  cl_assert(!pbl_net__buf_pull(b, CONFIG_NET_BUF_SIZE + 1U));
  cl_assert(pbl_net__buf_pull(b, 20U));
  cl_assert(pbl_net__buf_data(b) == &b->data[20]);
  cl_assert(!pbl_net__buf_trim(b, CONFIG_NET_BUF_SIZE));
  cl_assert(pbl_net__buf_trim(b, 4U));
  cl_assert_equal_i(b->len, 4);
}

void test_net_util__reader_fails_closed(void) {
  const uint8_t bytes[] = {0x12, 0x34, 0x56, 0x78, 0x9A};
  struct pbl_net__rd rd = pbl_net__rd(bytes, sizeof(bytes));

  cl_assert_equal_i(pbl_net__rd_be32(&rd), 0x12345678);
  cl_assert(pbl_net__rd_ok(&rd));
  cl_assert_equal_i(pbl_net__rd_be16(&rd), 0);
  cl_assert(!pbl_net__rd_ok(&rd));
  // A failed reader stays failed, even for what would fit
  cl_assert_equal_i(pbl_net__rd_u8(&rd), 0);
  cl_assert_equal_i(pbl_net__rd_left(&rd), 0);
}

void test_net_util__reader_huge_skip(void) {
  const uint8_t bytes[4] = {0};
  struct pbl_net__rd rd = pbl_net__rd(bytes, sizeof(bytes));

  cl_assert(!pbl_net__rd_skip(&rd, SIZE_MAX));
  cl_assert(!pbl_net__rd_ok(&rd));
}

// The example of RFC 1071 section 3
void test_net_util__cksum_rfc1071(void) {
  const uint8_t data[] = {0x00, 0x01, 0xF2, 0x03, 0xF4, 0xF5, 0xF6, 0xF7};

  cl_assert_equal_i(pbl_net__cksum_finish(pbl_net__cksum_add(0U, data, sizeof(data))),
                    (uint16_t)~0xDDF2U);
}

void test_net_util__cksum_pieces_and_odd_tail(void) {
  uint8_t data[1501];
  uint32_t sum;
  uint16_t whole;

  for (size_t i = 0; i < sizeof(data); i++) {
    data[i] = (uint8_t)(i * 7U + 3U);
  }

  whole = pbl_net__cksum_finish(pbl_net__cksum_add(0U, data, sizeof(data)));
  sum = pbl_net__cksum_add(0U, data, 20U);
  sum = pbl_net__cksum_add(sum, &data[20], sizeof(data) - 20U);
  cl_assert_equal_i(pbl_net__cksum_finish(sum), whole);
}

void test_net_util__cksum_verifies_to_zero(void) {
  uint8_t data[] = {0x45, 0x00, 0x00, 0x1C, 0x00, 0x00, 0x40, 0x00, 0x40, 0x01,
                    0x00, 0x00, 0xC0, 0xA8, 0x00, 0x01, 0xC0, 0xA8, 0x00, 0x02};
  uint16_t c = pbl_net__cksum_finish(pbl_net__cksum_add(0U, data, sizeof(data)));

  pbl_put_be16(c, &data[10]);
  cl_assert_equal_i(pbl_net__cksum_finish(pbl_net__cksum_add(0U, data, sizeof(data))), 0);
}

// The test vector of the SipHash paper, appendix A
void test_net_util__siphash_vector(void) {
  uint8_t key[16];
  uint8_t msg[15];

  for (size_t i = 0; i < sizeof(key); i++) {
    key[i] = (uint8_t)i;
  }
  for (size_t i = 0; i < sizeof(msg); i++) {
    msg[i] = (uint8_t)i;
  }

  cl_assert(pbl_net__siphash(key, msg, sizeof(msg)) == 0xA129CA6149BE45E5ULL);
}

void test_net_util__random_init_needs_the_rng(void) {
  s_rng_ret = -EIO;
  cl_assert_equal_i(pbl_net__random_init(), -EIO);

  s_rng_ret = 0;
  cl_assert_equal_i(pbl_net__random_init(), 0);
  cl_assert(pbl_net__keyed_hash("a", 1U) == pbl_net__keyed_hash("a", 1U));
  cl_assert(pbl_net__keyed_hash("a", 1U) != pbl_net__keyed_hash("b", 1U));
}

void test_net_util__parked_at_most_half_the_tx_pool(void) {
  struct pbl_net__buf *b[CONFIG_NET_BUF_TX_COUNT];

  for (size_t i = 0; i < CONFIG_NET_BUF_TX_COUNT; i++) {
    b[i] = pbl_net__buf_alloc(PBL_NET__BUF_TX, 0U);
  }

  for (size_t i = 0; i < PBL_NET__BUF_MAX_PARKED; i++) {
    cl_assert(pbl_net__buf_park(b[i]));
  }
  cl_assert(pbl_net__buf_park(b[0]));
  cl_assert(!pbl_net__buf_park(b[PBL_NET__BUF_MAX_PARKED]));

  // Freed, it makes room
  pbl_net__buf_free(b[0]);
  cl_assert(pbl_net__buf_park(b[PBL_NET__BUF_MAX_PARKED]));

  for (size_t i = 1; i < CONFIG_NET_BUF_TX_COUNT; i++) {
    pbl_net__buf_free(b[i]);
  }
  cl_assert_equal_i(pbl_net__buf_available(PBL_NET__BUF_TX), CONFIG_NET_BUF_TX_COUNT);
}

void test_net_util__ipv4_text(void) {
  static const char *const bad[] = {"",         "1.2.3",  "1.2.3.4.", "1.2.3.4.5", "256.0.0.1",
                                    "01.2.3.4", "1..3.4", "1.2.3.4 ", "a.b.c.d",   "1234.0.0.1"};
  struct pbl_net_ipv4_addr a = {{9, 9, 9, 9}};
  char buf[PBL_NET_IPV4_STR_LEN];

  cl_assert_equal_i(pbl_net_ipv4_from_str("192.0.2.255", &a), 0);
  cl_assert(memcmp(a.b, (uint8_t[]){192, 0, 2, 255}, 4) == 0);
  pbl_net_ipv4_to_str(&a, buf);
  cl_assert_equal_s(buf, "192.0.2.255");

  for (size_t i = 0U; i < sizeof(bad) / sizeof(bad[0]); i++) {
    cl_assert_equal_i(pbl_net_ipv4_from_str(bad[i], &a), -EINVAL);
    cl_assert(memcmp(a.b, (uint8_t[]){192, 0, 2, 255}, 4) == 0);
  }
}

void test_net_util__ipv6_text(void) {
  static const struct {
    const char *in;
    const char *out;
  } good[] = {
    {"2001:db8::1", "2001:db8::1"},
    {"::", "::"},
    {"::1", "::1"},
    {"fe80::", "fe80::"},
    {"2001:DB8:0:0:1:0:0:1", "2001:db8::1:0:0:1"},
    {"2001:db8:0:1:1:1:1:1", "2001:db8:0:1:1:1:1:1"},
    {"0:0:1:0:0:0:1:0", "0:0:1::1:0"},
  };
  static const char *const bad[] = {
    "",        ":",  ":::", "1::2::3", "1:2:3:4:5:6:7",     "1:2:3:4:5:6:7:8:9",
    "12345::", "1:", ":1",  "g::",     "::1:2:3:4:5:6:7:8", "1.2.3.4"
  };
  struct pbl_net_ipv6_addr a;
  char buf[PBL_NET_IPV6_STR_LEN];

  for (size_t i = 0U; i < sizeof(good) / sizeof(good[0]); i++) {
    cl_assert_equal_i(pbl_net_ipv6_from_str(good[i].in, &a), 0);
    pbl_net_ipv6_to_str(&a, buf);
    cl_assert_equal_s(buf, good[i].out);
  }

  for (size_t i = 0U; i < sizeof(bad) / sizeof(bad[0]); i++) {
    cl_assert_equal_i(pbl_net_ipv6_from_str(bad[i], &a), -EINVAL);
  }
}
