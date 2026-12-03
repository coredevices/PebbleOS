/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/assert.h>
#include <pbl/util/math.h>
#include <pbl/util/ringbuf.h>

void pbl_ringbuf_init(struct pbl_ringbuf *rb, uint8_t *data, size_t size) {
  PBL_UTIL_ASSERT(size != 0U && (size & (size - 1U)) == 0U);

  rb->data = data;
  rb->size = size;
  pbl_ringbuf_reset(rb);
}

void pbl_ringbuf_reset(struct pbl_ringbuf *rb) {
  atomic_store(&rb->head, 0U);
  atomic_store(&rb->tail, 0U);
}

size_t pbl_ringbuf_len(const struct pbl_ringbuf *rb) {
  return atomic_load(&rb->head) - atomic_load(&rb->tail);
}

size_t pbl_ringbuf_space(const struct pbl_ringbuf *rb) {
  return rb->size - pbl_ringbuf_len(rb);
}

size_t pbl_ringbuf_put(struct pbl_ringbuf *rb, const void *data, size_t len) {
  const size_t head = atomic_load(&rb->head);
  const size_t at = head & (rb->size - 1U);
  size_t first;

  len = PBL_MIN(len, rb->size - (head - atomic_load(&rb->tail)));
  first = PBL_MIN(len, rb->size - at);
  memcpy(&rb->data[at], data, first);
  memcpy(rb->data, (const uint8_t *)data + first, len - first);
  atomic_store(&rb->head, head + len);

  return len;
}

size_t pbl_ringbuf_get(struct pbl_ringbuf *rb, void *data, size_t len) {
  const size_t tail = atomic_load(&rb->tail);
  const size_t at = tail & (rb->size - 1U);
  size_t first;

  len = PBL_MIN(len, atomic_load(&rb->head) - tail);
  first = PBL_MIN(len, rb->size - at);
  memcpy(data, &rb->data[at], first);
  memcpy((uint8_t *)data + first, rb->data, len - first);
  atomic_store(&rb->tail, tail + len);

  return len;
}
