/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"

#include "net_private.h"

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/util/size.h>

static_assert(CONFIG_NET_BUF_SIZE >= PBL_NET__HEADROOM + PBL_NET__MTU,
              "a buffer holds the largest payload behind every header");

static struct pbl_net__buf s_rx[CONFIG_NET_BUF_RX_COUNT];
static struct pbl_net__buf s_tx[CONFIG_NET_BUF_TX_COUNT];
static struct pbl_net__buf *s_free[2];
static size_t s_available[2];

static void prv_fill(enum pbl_net__buf_pool pool, struct pbl_net__buf *bufs, size_t n) {
  s_free[pool] = nullptr;
  s_available[pool] = 0U;

  for (size_t i = 0U; i < n; i++) {
    bufs[i].pool = (uint8_t)pool;
    pbl_net__buf_free(&bufs[i]);
  }
}

void pbl_net__buf_init(void) {
  prv_fill(PBL_NET__BUF_RX, s_rx, PBL_ARRAY_SIZE(s_rx));
  prv_fill(PBL_NET__BUF_TX, s_tx, PBL_ARRAY_SIZE(s_tx));
}

struct pbl_net__buf *pbl_net__buf_alloc(enum pbl_net__buf_pool pool, size_t headroom) {
  struct pbl_net__buf *b = s_free[pool];

  if (b == nullptr || headroom > sizeof(b->data)) {
    return nullptr;
  }

  s_free[pool] = b->next;
  s_available[pool]--;

  b->next = nullptr;
  b->off = (uint16_t)headroom;
  b->len = 0U;

  return b;
}

void pbl_net__buf_free(struct pbl_net__buf *b) {
  if (b == nullptr) {
    return;
  }

  PBL_ASSERTN(b->pool <= PBL_NET__BUF_TX);

  b->next = s_free[b->pool];
  s_free[b->pool] = b;
  s_available[b->pool]++;
}

size_t pbl_net__buf_available(enum pbl_net__buf_pool pool) {
  return s_available[pool];
}

uint8_t *pbl_net__buf_push(struct pbl_net__buf *b, size_t n) {
  if (n > b->off) {
    return nullptr;
  }

  b->off = (uint16_t)(b->off - n);
  b->len = (uint16_t)(b->len + n);

  return &b->data[b->off];
}

uint8_t *pbl_net__buf_put(struct pbl_net__buf *b, size_t n) {
  size_t end = (size_t)b->off + b->len;
  uint8_t *p;

  if (n > sizeof(b->data) - end) {
    return nullptr;
  }

  p = &b->data[end];
  b->len = (uint16_t)(b->len + n);

  return p;
}

bool pbl_net__buf_pull(struct pbl_net__buf *b, size_t n) {
  if (n > b->len) {
    return false;
  }

  b->off = (uint16_t)(b->off + n);
  b->len = (uint16_t)(b->len - n);

  return true;
}

bool pbl_net__buf_trim(struct pbl_net__buf *b, size_t len) {
  if (len > b->len) {
    return false;
  }

  b->len = (uint16_t)len;

  return true;
}
