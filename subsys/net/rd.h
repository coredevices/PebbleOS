/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/util/byteorder.h>

// A reader of untrusted packet bytes. A read past the end yields zeros and marks the reader
// failed, so a parser reads its fields then checks once: no read ever leaves the bytes it was
// given. Multi-byte fields are in network order.

struct pbl_net__rd {
  const uint8_t *p;
  size_t len;
  bool err;
};

static inline struct pbl_net__rd pbl_net__rd(const void *p, size_t len) {
  return (struct pbl_net__rd){.p = p, .len = len, .err = false};
}

static inline bool pbl_net__rd_ok(const struct pbl_net__rd *rd) {
  return !rd->err;
}

static inline size_t pbl_net__rd_left(const struct pbl_net__rd *rd) {
  return rd->err ? 0U : rd->len;
}

// Returns the next @p n bytes and moves past them, or NULL, failing the reader, if fewer are left.
static inline const uint8_t *pbl_net__rd_bytes(struct pbl_net__rd *rd, size_t n) {
  const uint8_t *p;

  if (rd->err || n > rd->len) {
    rd->err = true;
    return nullptr;
  }

  p = rd->p;
  rd->p += n;
  rd->len -= n;

  return p;
}

static inline bool pbl_net__rd_skip(struct pbl_net__rd *rd, size_t n) {
  return pbl_net__rd_bytes(rd, n) != nullptr;
}

static inline uint8_t pbl_net__rd_u8(struct pbl_net__rd *rd) {
  const uint8_t *p = pbl_net__rd_bytes(rd, 1U);

  return p != nullptr ? p[0] : 0U;
}

static inline uint16_t pbl_net__rd_be16(struct pbl_net__rd *rd) {
  const uint8_t *p = pbl_net__rd_bytes(rd, 2U);

  return p != nullptr ? pbl_get_be16(p) : 0U;
}

static inline uint32_t pbl_net__rd_be32(struct pbl_net__rd *rd) {
  const uint8_t *p = pbl_net__rd_bytes(rd, 4U);

  return p != nullptr ? pbl_get_be32(p) : 0U;
}
