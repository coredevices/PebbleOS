/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/ringbuf.h>

#include <clar.h>

PBL_RINGBUF_DEFINE(s_rb, 8);

void test_ringbuf__initialize(void) {
  pbl_ringbuf_reset(&s_rb);
}

void test_ringbuf__cleanup(void) {
}

void test_ringbuf__starts_empty(void) {
  uint8_t out[4];

  cl_assert_equal_i(pbl_ringbuf_len(&s_rb), 0);
  cl_assert_equal_i(pbl_ringbuf_space(&s_rb), 8);
  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, out, sizeof(out)), 0);
}

void test_ringbuf__gives_back_what_was_put_in_order(void) {
  const uint8_t in[] = {1, 2, 3, 4, 5};
  uint8_t out[5] = {0};

  cl_assert_equal_i(pbl_ringbuf_put(&s_rb, in, sizeof(in)), 5);
  cl_assert_equal_i(pbl_ringbuf_len(&s_rb), 5);
  cl_assert_equal_i(pbl_ringbuf_space(&s_rb), 3);

  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, out, 2), 2);
  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, &out[2], 3), 3);
  cl_assert_equal_m(out, in, sizeof(in));
  cl_assert_equal_i(pbl_ringbuf_len(&s_rb), 0);
}

void test_ringbuf__takes_only_what_fits(void) {
  const uint8_t in[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  uint8_t out[10] = {0};

  cl_assert_equal_i(pbl_ringbuf_put(&s_rb, in, sizeof(in)), 8);
  cl_assert_equal_i(pbl_ringbuf_space(&s_rb), 0);
  cl_assert_equal_i(pbl_ringbuf_put(&s_rb, in, 1), 0);

  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, out, sizeof(out)), 8);
  cl_assert_equal_m(out, in, 8);
}

void test_ringbuf__wraps_around_its_storage(void) {
  const uint8_t in[] = {1, 2, 3, 4, 5, 6};
  uint8_t out[6];

  /* The second write and the second read both go over the end of the storage */
  cl_assert_equal_i(pbl_ringbuf_put(&s_rb, in, 6), 6);
  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, out, 5), 5);
  cl_assert_equal_i(pbl_ringbuf_put(&s_rb, in, 6), 6);
  cl_assert_equal_i(pbl_ringbuf_len(&s_rb), 7);

  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, out, 1), 1);
  cl_assert_equal_i(out[0], 6);
  memset(out, 0, sizeof(out));
  cl_assert_equal_i(pbl_ringbuf_get(&s_rb, out, sizeof(out)), 6);
  cl_assert_equal_m(out, in, sizeof(in));
}

void test_ringbuf__keeps_counting_when_the_indices_overflow(void) {
  static uint8_t data[4];
  struct pbl_ringbuf rb;
  const uint8_t in[] = {1, 2, 3};
  uint8_t out[3] = {0};

  pbl_ringbuf_init(&rb, data, sizeof(data));
  atomic_store(&rb.head, SIZE_MAX - 1U);
  atomic_store(&rb.tail, SIZE_MAX - 1U);

  cl_assert_equal_i(pbl_ringbuf_put(&rb, in, sizeof(in)), 3);
  cl_assert_equal_i(pbl_ringbuf_len(&rb), 3);
  cl_assert_equal_i(pbl_ringbuf_space(&rb), 1);
  cl_assert_equal_i(pbl_ringbuf_get(&rb, out, sizeof(out)), 3);
  cl_assert_equal_m(out, in, sizeof(in));
}

void test_ringbuf__is_empty_after_a_reset(void) {
  const uint8_t in[] = {1, 2, 3};

  cl_assert_equal_i(pbl_ringbuf_put(&s_rb, in, sizeof(in)), 3);
  pbl_ringbuf_reset(&s_rb);
  cl_assert_equal_i(pbl_ringbuf_len(&s_rb), 0);
  cl_assert_equal_i(pbl_ringbuf_space(&s_rb), 8);
}
