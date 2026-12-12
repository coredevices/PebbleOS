/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/util/buffer.h>

#include <pbl_test.h>

static struct pbl_buffer *prv_create(size_t capacity) {
  struct pbl_buffer *b = malloc(sizeof(*b) + capacity);
  pbl_buffer_init(b, capacity);
  return b;
}

static const char *test_data = "This is a very complicated case, Maude.";

PBL_TEST(buffer, should_add_data_until_full) {
  const size_t buffer_size = 101;

  struct pbl_buffer *b = prv_create(buffer_size);

  int bytes_written = 0;
  int num_elements = buffer_size / sizeof(test_data);
  for (int i = 0; i < num_elements; ++i) {
    pbl_test_assert_eq(b->bytes_written, i * sizeof(test_data));
    pbl_test_assert_eq((b->length - b->bytes_written), buffer_size - (i * sizeof(test_data)));
    bytes_written += pbl_buffer_add(b, test_data, sizeof(test_data));
    pbl_test_assert_eq(bytes_written, (i + 1) * sizeof(test_data));
    pbl_test_assert_eq((b->length - b->bytes_written), buffer_size - ((i + 1) * sizeof(test_data)));
  }

  pbl_test_assert((b->length - b->bytes_written) > 0);
  bytes_written = pbl_buffer_add(b, test_data, sizeof(test_data));
  pbl_test_assert_eq(bytes_written, 0);

  free(b);
}

PBL_TEST(buffer, cannot_remove_beyond_written) {
  struct pbl_buffer *b = prv_create(5);
  pbl_test_assert_eq(0, pbl_buffer_remove(b, 0, 0));
  pbl_test_assert_panic(pbl_buffer_remove(b, 0, 1));

  uint8_t b1 = 1;
  pbl_buffer_add(b, &b1, sizeof(uint8_t));
  pbl_test_assert_panic(pbl_buffer_remove(b, 0, 2));
  pbl_test_assert_eq(1, b->bytes_written);

  pbl_test_assert_eq(1, pbl_buffer_remove(b, 0, 1));
  pbl_test_assert_eq(0, b->bytes_written);

  free(b);
}

PBL_TEST(buffer, can_remove) {
  uint8_t b1 = 1;
  uint8_t b2 = 2;
  uint8_t b3 = 3;
  uint8_t b4 = 4;

  struct pbl_buffer *b = prv_create(5);
  // works on empty buffer
  pbl_test_assert_eq(0, pbl_buffer_remove(b, 0, 0));

  pbl_buffer_add(b, &b1, sizeof(uint8_t));
  pbl_buffer_add(b, &b2, sizeof(uint8_t));
  pbl_buffer_add(b, &b3, sizeof(uint8_t));
  pbl_buffer_add(b, &b4, sizeof(uint8_t));

  // handles out of bounds cases
  pbl_test_assert_panic(pbl_buffer_remove(b, 0, 5));
  pbl_test_assert_panic(pbl_buffer_remove(b, 1, 4));

  pbl_test_assert_eq(4, b->bytes_written);
  pbl_test_assert_eq(b->data[0], b1);
  pbl_test_assert_eq(b->data[1], b2);
  pbl_test_assert_eq(b->data[2], b3);
  pbl_test_assert_eq(b->data[3], b4);

  // moves removed remaining bytes to close the gap
  pbl_test_assert_eq(2, pbl_buffer_remove(b, 1 * sizeof(uint8_t), 2 * sizeof(uint8_t)));
  pbl_test_assert_eq(2, b->bytes_written);
  pbl_test_assert_eq(b->data[0], b1);
  pbl_test_assert_eq(b->data[1], b4);

  free(b);
}

PBL_TEST(buffer, can_remove_interior_data) {
  uint8_t b1 = 1;
  uint8_t b2 = 2;
  uint8_t b3 = 3;
  uint8_t b4 = 4;

  struct pbl_buffer *b = prv_create(4);
  pbl_buffer_add(b, &b1, sizeof(uint8_t));
  pbl_buffer_add(b, &b2, sizeof(uint8_t));
  pbl_buffer_add(b, &b3, sizeof(uint8_t));
  pbl_buffer_add(b, &b4, sizeof(uint8_t));

  // removing second element shifts elements three and four to overwrite it
  pbl_test_assert_eq(sizeof(uint8_t), pbl_buffer_remove(b, 1 * sizeof(uint8_t), sizeof(uint8_t)));
  pbl_test_assert_eq(b->bytes_written, 3);
  pbl_test_assert_eq(b->data[0], b1);
  pbl_test_assert_eq(b->data[1], b3);
  pbl_test_assert_eq(b->data[2], b4);

  free(b);
}

PBL_TEST(buffer, can_read_and_write_uint32) {
  uint32_t expected = 0x12345678;

  struct pbl_buffer *b = prv_create(4);

  pbl_buffer_add(b, &expected, sizeof(expected));
  pbl_test_assert_eq(expected, *(uint32_t *)b->data);

  free(b);
}
