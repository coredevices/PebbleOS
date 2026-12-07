/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"

#include <pbl/net/sntp.h>

static const uint8_t s_nonce[8] = {1, 2, 3, 4, 5, 6, 7, 8};

// 2026-01-01T00:00:00Z: in NTP seconds, and as milliseconds since 1970
#define NTP_2026 3976214400U
#define MS_2026  1767225600000ULL

// An answer of a synchronized server: received at NTP_2026, sent half a second later
static void prv_answer(uint8_t *m) {
  memset(m, 0, 48);
  m[0] = (0U << 6) | (4U << 3) | 4U;
  m[1] = 2U;
  pbl_put_be32(0x00000100U, &m[4]);
  pbl_put_be32(0x00000200U, &m[8]);
  memcpy(&m[24], s_nonce, 8);
  pbl_put_be32(NTP_2026, &m[32]);
  pbl_put_be32(NTP_2026, &m[40]);
  pbl_put_be32(0x80000000U, &m[44]);
}

static int prv_parse(const uint8_t *m, uint64_t *rx, uint64_t *tx) {
  return pbl_net__sntp_parse(m, 48, s_nonce, rx, tx);
}

void test_net_sntp__initialize(void) {
  net_test_setup();
}

void test_net_sntp__answer_taken(void) {
  uint8_t m[48];
  uint64_t rx, tx;

  prv_answer(m);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), 0);
  cl_assert(rx == MS_2026);
  cl_assert(tx == MS_2026 + 500U);

  // NTPv3 too
  m[0] = (3U << 3) | 4U;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), 0);
}

void test_net_sntp__not_the_answer(void) {
  uint8_t m[48];
  uint64_t rx, tx;

  prv_answer(m);
  cl_assert_equal_i(pbl_net__sntp_parse(m, 47, s_nonce, &rx, &tx), -EBADMSG);

  // Another origin: not our query
  m[31] ^= 1U;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);

  // Not from a server, or of another version
  prv_answer(m);
  m[0] = (4U << 3) | 3U;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);
  m[0] = (2U << 3) | 4U;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);

  // Sent before received, or before 1970
  prv_answer(m);
  pbl_put_be32(NTP_2026 - 1U, &m[40]);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);
  prv_answer(m);
  pbl_put_be32(0x80000000U, &m[32]);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);

  // A zero timestamp is no time, not the start of the next era
  prv_answer(m);
  memset(&m[40], 0, 8);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);
  memset(&m[32], 0, 8);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);
  prv_answer(m);
  memset(&m[32], 0, 8);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);
}

void test_net_sntp__refused_or_not_synchronized(void) {
  uint8_t m[48];
  uint64_t rx, tx;

  // Kiss-o'-death, checked against the origin first
  prv_answer(m);
  m[1] = 0U;
  memcpy(&m[12], "RATE", 4);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -ECONNREFUSED);
  m[24] ^= 1U;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EBADMSG);

  prv_answer(m);
  m[0] |= 3U << 6;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EAGAIN);

  prv_answer(m);
  m[1] = 16U;
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EAGAIN);

  // Too far from its reference: 2 s of half the root delay and 3.5 s of dispersion
  prv_answer(m);
  pbl_put_be32(4U << 16, &m[4]);
  pbl_put_be32((3U << 16) | 0x8000U, &m[8]);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), -EAGAIN);
}

void test_net_sntp__next_era(void) {
  uint8_t m[48];
  uint64_t rx, tx;

  // Past 2036, the seconds wrap: 1 is 2036-02-07T06:28:17Z
  prv_answer(m);
  pbl_put_be32(1U, &m[32]);
  pbl_put_be32(1U, &m[40]);
  cl_assert_equal_i(prv_parse(m, &rx, &tx), 0);
  cl_assert(rx == 2085978497000ULL);
}

void test_net_sntp__bad_address(void) {
  struct pbl_net_sntp_time t;

  cl_assert_equal_i(pbl_net_sntp_query(&(struct pbl_net_sockaddr){0}, &t, PBL_NO_WAIT), -EINVAL);
}
