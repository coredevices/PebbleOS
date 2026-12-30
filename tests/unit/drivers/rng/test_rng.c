/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/rng/driver.h>

#include <pbl_test.h>

static int s_init_ret;
static uint32_t s_next;
static int s_words;
static int s_fail_at;

static int prv_init(const struct pbl_rng *rng) {
  return s_init_ret;
}

static int prv_read_word(const struct pbl_rng *rng, uint32_t *word) {
  s_words++;
  if (s_words == s_fail_at) {
    return -EIO;
  }
  *word = s_next;
  s_next += 0x04040404U;
  return 0;
}

static const struct pbl_rng_ops s_ops = {
  .init = prv_init,
  .read_word = prv_read_word,
};

static const struct pbl_rng_ops s_no_init_ops = {
  .read_word = prv_read_word,
};

PBL_RNG_STATE_DEFINE(s_rng);
static const struct pbl_rng s_rng = PBL_RNG_INIT(s_rng, "rng", nullptr, &s_ops);

PBL_RNG_STATE_DEFINE(s_plain);
static const struct pbl_rng s_plain = PBL_RNG_INIT(s_plain, "plain", nullptr, &s_no_init_ops);

PBL_TEST_SETUP(rng) {
  s_rng_device_state = (struct pbl_device_state){0};
  s_plain_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_next = 0x03020100U;
  s_words = 0;
  s_fail_at = 0;
}

PBL_TEST(rng, fills_buffer_word_by_word) {
  uint8_t buf[11];
  uint8_t guard[2] = {0xaa, 0xaa};
  struct {
    uint8_t buf[6];
    uint8_t guard[2];
  } partial = {.guard = {0xaa, 0xaa}};

  pbl_test_assert_eq(pbl_device_init(&s_rng.dev), 0);
  pbl_test_assert_eq(pbl_rng_read(&s_rng, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(s_words, 3);
  for (size_t i = 0; i < sizeof(buf); i++) {
    pbl_test_assert_eq(buf[i], i);
  }

  s_next = 0x03020100U;
  pbl_test_assert_eq(pbl_rng_read(&s_rng, partial.buf, sizeof(partial.buf)), 0);
  pbl_test_assert_eq(s_words, 5);
  pbl_test_assert_mem_eq(partial.guard, guard, sizeof(guard));
}

PBL_TEST(rng, empty_read) {
  pbl_test_assert_eq(pbl_device_init(&s_plain.dev), 0);
  pbl_test_assert_eq(pbl_rng_read(&s_plain, nullptr, 0), 0);
  pbl_test_assert_eq(s_words, 0);
}

PBL_TEST(rng, error_stops_read) {
  uint8_t buf[12] = {0};

  pbl_test_assert_eq(pbl_device_init(&s_rng.dev), 0);
  s_fail_at = 2;
  pbl_test_assert_eq(pbl_rng_read(&s_rng, buf, sizeof(buf)), -EIO);
  pbl_test_assert_eq(s_words, 2);
}

PBL_TEST(rng, not_ready) {
  uint8_t buf[4];

  pbl_test_assert_eq(pbl_rng_read(&s_rng, buf, sizeof(buf)), -ENODEV);
  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_rng.dev), -EIO);
  pbl_test_assert_eq(pbl_rng_read(&s_rng, buf, sizeof(buf)), -ENODEV);
  pbl_test_assert_eq(s_words, 0);
}
