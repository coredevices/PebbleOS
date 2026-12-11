/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/ringbuf.h>

#include <pbl_test.h>

PBL_RINGBUF_DEFINE(s_rb, 8);

PBL_TEST_SETUP(ringbuf) {
  pbl_ringbuf_reset(&s_rb);
}

PBL_TEST_TEARDOWN(ringbuf) {
}

PBL_TEST(ringbuf, starts_empty) {
  uint8_t out[4];

  pbl_test_assert_eq(pbl_ringbuf_len(&s_rb), 0);
  pbl_test_assert_eq(pbl_ringbuf_space(&s_rb), 8);
  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, out, sizeof(out)), 0);
}

PBL_TEST(ringbuf, gives_back_what_was_put_in_order) {
  const uint8_t in[] = {1, 2, 3, 4, 5};
  uint8_t out[5] = {0};

  pbl_test_assert_eq(pbl_ringbuf_put(&s_rb, in, sizeof(in)), 5);
  pbl_test_assert_eq(pbl_ringbuf_len(&s_rb), 5);
  pbl_test_assert_eq(pbl_ringbuf_space(&s_rb), 3);

  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, out, 2), 2);
  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, &out[2], 3), 3);
  pbl_test_assert_mem_eq(out, in, sizeof(in));
  pbl_test_assert_eq(pbl_ringbuf_len(&s_rb), 0);
}

PBL_TEST(ringbuf, takes_only_what_fits) {
  const uint8_t in[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  uint8_t out[10] = {0};

  pbl_test_assert_eq(pbl_ringbuf_put(&s_rb, in, sizeof(in)), 8);
  pbl_test_assert_eq(pbl_ringbuf_space(&s_rb), 0);
  pbl_test_assert_eq(pbl_ringbuf_put(&s_rb, in, 1), 0);

  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, out, sizeof(out)), 8);
  pbl_test_assert_mem_eq(out, in, 8);
}

PBL_TEST(ringbuf, wraps_around_its_storage) {
  const uint8_t in[] = {1, 2, 3, 4, 5, 6};
  uint8_t out[6];

  /* The second write and the second read both go over the end of the storage */
  pbl_test_assert_eq(pbl_ringbuf_put(&s_rb, in, 6), 6);
  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, out, 5), 5);
  pbl_test_assert_eq(pbl_ringbuf_put(&s_rb, in, 6), 6);
  pbl_test_assert_eq(pbl_ringbuf_len(&s_rb), 7);

  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, out, 1), 1);
  pbl_test_assert_eq(out[0], 6);
  memset(out, 0, sizeof(out));
  pbl_test_assert_eq(pbl_ringbuf_get(&s_rb, out, sizeof(out)), 6);
  pbl_test_assert_mem_eq(out, in, sizeof(in));
}

PBL_TEST(ringbuf, keeps_counting_when_the_indices_overflow) {
  static uint8_t data[4];
  struct pbl_ringbuf rb;
  const uint8_t in[] = {1, 2, 3};
  uint8_t out[3] = {0};

  pbl_ringbuf_init(&rb, data, sizeof(data));
  atomic_store(&rb.head, SIZE_MAX - 1U);
  atomic_store(&rb.tail, SIZE_MAX - 1U);

  pbl_test_assert_eq(pbl_ringbuf_put(&rb, in, sizeof(in)), 3);
  pbl_test_assert_eq(pbl_ringbuf_len(&rb), 3);
  pbl_test_assert_eq(pbl_ringbuf_space(&rb), 1);
  pbl_test_assert_eq(pbl_ringbuf_get(&rb, out, sizeof(out)), 3);
  pbl_test_assert_mem_eq(out, in, sizeof(in));
}

PBL_TEST(ringbuf, is_empty_after_a_reset) {
  const uint8_t in[] = {1, 2, 3};

  pbl_test_assert_eq(pbl_ringbuf_put(&s_rb, in, sizeof(in)), 3);
  pbl_ringbuf_reset(&s_rb);
  pbl_test_assert_eq(pbl_ringbuf_len(&s_rb), 0);
  pbl_test_assert_eq(pbl_ringbuf_space(&s_rb), 8);
}
