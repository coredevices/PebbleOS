/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#include "freeink_catalog.h"

#include <errno.h>
#include <string.h>

#include <FreeInkDictionary.inc>

#define FI_LOCALE(code, label, table, pool, crc) {table, pool, crc},
const FreeInkLocale freeink_catalog__locales[] = {FI_MENU_ROWS(FI_LOCALE)};
#undef FI_LOCALE

// Messages are sorted by decoded length. Each run stores a 15-bit pool
// offset and the index of its length. No second resource read is needed.
static int prv_length(unsigned pool, unsigned pos) {
  if (pos == 0x7fffu)
    return 0;
  unsigned first = s_pools[pool], lo = first, hi = s_pools[pool + 1];
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    const uint8_t *run = s_runs + 3 * mid;
    if (pos < run[0] + 256u * run[1])
      hi = mid;
    else
      lo = mid + 1;
  }
  return lo == first ? -EIO : s_lengths[s_runs[3 * lo - 1]];
}

// Expand the compressed hash slots backwards in gettext's own buffer.
static int prv_hash(uint32_t offset, uint8_t *bytes, size_t count) {
  if ((offset | count) & 3u)
    return -EINVAL;
  if (freeink_catalog__read_resource(28 + (offset - 28) / 2, bytes, count / 2) != 0)
    return -EIO;
  for (size_t i = count / 4; i > 0; --i) {
    size_t src = (i - 1) * 2;
    uint32_t slot = bytes[src] + (bytes[src + 1] << 8u);
    memcpy(bytes + 2 * src, &slot, sizeof(slot));
  }
  return 0;
}

// Bytes in the resource are canonical prefix codes. The small, immutable
// dictionary in the app expands each symbol directly into gettext's buffer.
static int prv_unpack(uint32_t source, uint32_t end, uint8_t *out, size_t size) {
  uint8_t buf[48];
  uint16_t pending[FI_MENU_DEPTH];
  size_t at = 0, loaded = 0, next = 0;
  unsigned bits = 0;
  uint32_t value = 0;
  while (size) {
    while (bits < 16) {
      if (at == loaded) {
        if (source >= end)
          break;
        loaded = end - source;
        if (loaded > sizeof(buf))
          loaded = sizeof(buf);
        if (freeink_catalog__read_resource(source, buf, loaded) != 0)
          return -EIO;
        source += loaded;
        at = 0;
      }
      value |= (uint32_t)buf[at++] << (24 - bits);
      bits += 8;
    }
    const unsigned prefix = value >> 16;
    const uint16_t *group = s_prefix;
    // The final group ends at 65535. The table is generated and linked with the decoder.
    while (prefix > group[0])
      group += 4;
    unsigned n = group[3];
    if (bits < n)
      return -EIO;
    unsigned token = group[2] + (prefix >> (16 - n)) - group[1];
    bits -= n;
    value <<= n;
    // Stop in the middle of a token when gettext requests a truncated string.
    for (;;) {
      uint16_t left = s_tokens[2 * token];
      if (!(left & 0x8000)) {
        if (next >= FI_MENU_DEPTH)
          return -EIO;
        pending[next++] = s_tokens[2 * token + 1];
        token = left;
        continue;
      }
      *out++ = (uint8_t)left;
      if (!--size || !next)
        break;
      token = pending[--next];
    }
  }
  return 0;
}

// The original gettext reader only asks for complete descriptors, the hash
// table, or part of one string. Expand just the descriptor being requested.
int freeink_catalog__read(void *data, uint32_t offset, void *bytes, size_t count) {
  const FreeInkLocale *locale = data;
  if (!locale || offset > FI_MENU_VIRTUAL_SIZE || count > FI_MENU_VIRTUAL_SIZE - offset)
    return -EINVAL;
  if (!count)
    return 0;
  if (!bytes)
    return -EINVAL;
  if (offset < FI_MENU_ORIG) {
    if (count > FI_MENU_ORIG - offset)
      return -EINVAL;
    if (offset >= 28)
      return prv_hash(offset, bytes, count);
    if (count > 28 - offset)
      return -EINVAL;
    return freeink_catalog__read_resource(offset, bytes, count);
  }
  if (offset < FI_MENU_TEXTS) {
    const int original = offset < FI_MENU_TRANS;
    const uint32_t within = offset - (original ? FI_MENU_ORIG : FI_MENU_TRANS);
    if (count != 8 || (within & 7u))
      return -EINVAL;
    const uint32_t base = original ? FI_MENU_KEYS_AT : locale->entries;
    uint8_t entry[2];
    if (freeink_catalog__read_resource(base + within / 4, entry, sizeof(entry)) != 0)
      return -EIO;
    const uint32_t pos = entry[0] + ((entry[1] & 0x7fu) << 8);
    const uint32_t pool = (entry[1] & 0x80u) ? 0 : 32768;
    int length = prv_length(pool ? (unsigned)(locale - freeink_catalog__locales) + 1 : 0, pos);
    if (length < 0)
      return length;
    const uint32_t descriptor[] = {(uint32_t)length, FI_MENU_TEXTS + pool + (length ? pos : 0)};
    memcpy(bytes, descriptor, sizeof(descriptor));
    return 0;
  }
  uint32_t pos = offset - FI_MENU_TEXTS;
  uint32_t base = pos < 32768 ? FI_MENU_SHARED : locale->strings;
  uint32_t end = pos < 32768
                     ? freeink_catalog__locales[0].strings
                     : (locale == &freeink_catalog__locales[FI_MENU_COUNT - 1] ? FI_MENU_TOTAL
                                                                               : locale[1].strings);
  pos &= 0x7fffu;
  if (end > FI_MENU_TOTAL || base > end || pos >= end - base)
    return -EIO;
  return prv_unpack(base + pos, end, bytes, count);
}
