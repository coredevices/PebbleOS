/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

static inline uint32_t fi_compose_pair(uint32_t base, uint32_t mark) {
  if (base > UINT16_MAX)
    return base;
  unsigned group;
  if (mark >= 0x300 && mark <= 0x345)
    group = mark - 0x300;
  else if (mark == 0x3099 || mark == 0x309a)
    group = 0x46 + mark - 0x3099;
  else
    return base;
  unsigned lo = s_first_pair[group], hi = s_first_pair[group + 1];
  while (lo < hi) {
    unsigned mid = lo + (hi - lo) / 2;
    uint32_t pair = s_pairs[mid];
    if (base == pair >> 16)
      return pair & 0xffff;
    if (base < pair >> 16)
      hi = mid;
    else
      lo = mid + 1;
  }
  return base;
}
