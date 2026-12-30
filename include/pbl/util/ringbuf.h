/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup util_ringbuf Ring buffer
 * @ingroup util
 * @brief Queue of bytes between one writer and one reader, without a lock.
 *
 * The writer and the reader may run in different contexts, an interrupt being one, as long as
 * there is one of each: the writer only moves the head and the reader only moves the tail. Data
 * that does not fit is not written, and the calls tell how much they took.
 *
 * @code{.c}
 * PBL_RINGBUF_DEFINE(s_samples, 1024);
 *
 * // The writer
 * if (pbl_ringbuf_put(&s_samples, frame, sizeof(frame)) < sizeof(frame)) {
 *   // overrun
 * }
 *
 * // The reader
 * size_t len = pbl_ringbuf_get(&s_samples, out, sizeof(out));
 * @endcode
 * @{
 */

/** @brief Ring buffer state. */
struct pbl_ringbuf {
  /** Storage. */
  uint8_t *data;
  /** Size of @ref data in bytes, a power of two. */
  size_t size;
  /** Bytes written so far; only the writer changes it. */
  atomic_size_t head;
  /** Bytes read so far; only the reader changes it. */
  atomic_size_t tail;
};

/**
 * @brief Define a ring buffer and its storage.
 *
 * @param _name Name of the ring buffer.
 * @param _size Size in bytes, a power of two.
 */
#define PBL_RINGBUF_DEFINE(_name, _size)                                                \
  static_assert(((_size) & ((_size) - 1U)) == 0U, "The size has to be a power of two"); \
  static uint8_t _name##_data[_size];                                                   \
  static struct pbl_ringbuf _name = {.data = _name##_data, .size = (_size)}

/**
 * @brief Initialize a ring buffer, empty.
 *
 * @param[out] rb Ring buffer.
 * @param data Storage, must outlive @p rb.
 * @param size Size of @p data in bytes, a power of two.
 */
void pbl_ringbuf_init(struct pbl_ringbuf *rb, uint8_t *data, size_t size);

/**
 * @brief Empty a ring buffer.
 *
 * Only while neither the writer nor the reader runs.
 *
 * @param rb Ring buffer.
 */
void pbl_ringbuf_reset(struct pbl_ringbuf *rb);

/**
 * @brief Get how many bytes there are to read.
 *
 * @param rb Ring buffer.
 * @return Bytes; the writer may add more meanwhile.
 */
size_t pbl_ringbuf_len(const struct pbl_ringbuf *rb);

/**
 * @brief Get how many bytes can be written.
 *
 * @param rb Ring buffer.
 * @return Bytes; the reader may make more room meanwhile.
 */
size_t pbl_ringbuf_space(const struct pbl_ringbuf *rb);

/**
 * @brief Write bytes. For the writer.
 *
 * @param rb Ring buffer.
 * @param data Bytes to write.
 * @param len How many.
 * @return How many were written: fewer than @p len if there was no room for all.
 */
size_t pbl_ringbuf_put(struct pbl_ringbuf *rb, const void *data, size_t len);

/**
 * @brief Read bytes. For the reader.
 *
 * @param rb Ring buffer.
 * @param[out] data Where to copy them.
 * @param len How many at most.
 * @return How many were read: fewer than @p len if there were not as many.
 */
size_t pbl_ringbuf_get(struct pbl_ringbuf *rb, void *data, size_t len);

/** @} */
