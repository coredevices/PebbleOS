/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "net_private.h"

#include <stdbool.h>
#include <stdint.h>

// A token bucket: @p per_s a second, with a burst, so a flood of requests costs a bounded number
// of replies.

struct pbl_net__rate {
  uint32_t tokens;
  uint64_t refill_ms;
};

static inline void pbl_net__rate_init(struct pbl_net__rate *r, uint32_t burst) {
  r->tokens = burst;
  r->refill_ms = pbl_net__now_ms();
}

static inline bool pbl_net__rate_take(struct pbl_net__rate *r, uint32_t per_s, uint32_t burst) {
  uint64_t now = pbl_net__now_ms();
  uint64_t add = (now - r->refill_ms) * per_s / 1000U;

  if (add > 0U) {
    r->tokens = (uint32_t)((uint64_t)r->tokens + add > burst ? burst : r->tokens + add);
    r->refill_ms = now;
  }

  if (r->tokens == 0U) {
    return false;
  }

  r->tokens--;

  return true;
}
