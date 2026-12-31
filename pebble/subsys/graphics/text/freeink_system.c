/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

// System faces share a binary projection over a Unicode scalar and a style slot.
#include "freeink_system.h"

#include "FreeInkModel.inc"
#include "freeink_compose.h"

#include <limits.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof(*(a)))

enum {
  ROWS = 128,
  BANDS = 10,
  CONTEXTS = 1 << 11,
  COLOR_START = CONTEXTS + 4,
  GROUPS = COUNT(s_head) / 32 - BANDS + 1
};

static_assert(COUNT(s_head) % 32 == 0 && COUNT(s_head) >= 32 * BANDS, "Invalid routing weights");
static_assert(COUNT(s_local) == ROWS * FI_RESIDENT, "Invalid emergency weights");
static_assert(COUNT(s_p) == COLOR_START + FI_SYSTEM_COLOR * (1 + 4 * 255), "Invalid predictor");

const FreeInkFace *freeink__face(unsigned face) {
  return face < COUNT(s_fonts) ? s_fonts + face : nullptr;
}

uint32_t freeink__pair(uint32_t base, uint32_t mark) {
  return fi_compose_pair(base, mark);
}

static bool prv_has(const FreeInkFace *info, uint32_t cp) {
  if (!info || cp > 0x10ffff)
    return false;
  unsigned lo = info->ranges, hi = lo + info->count;
  while (lo < hi) {
    unsigned m = (lo + hi) / 2;
    uint32_t range = s_regions[m];
    uint32_t first = range & 0x1fffffu;
    if (cp < first)
      hi = m;
    else if (cp > first + (range >> 21))
      lo = m + 1;
    else
      return true;
  }
  return false;
}

static uint32_t prv_mix(uint32_t x) {
  x = (x ^ (x >> 16)) * 0x7feb352du;
  x = (x ^ (x >> 15)) * 0x846ca68bu;
  return x ^ (x >> 16);
}

// The first 6 outputs give advance in pixels. The next 10 choose a group of
// shared shape weights. Layout uses only this layer, which lives on the MCU.
static uint16_t prv_route(uint32_t key) {
  uint32_t r = prv_mix(key ^ (FI_SEED * 0x9e3779b9u));
  unsigned start = ((uint64_t)r * GROUPS) >> 32;
  const uint16_t *w = s_head + 32 * start;
  unsigned v = 0;
  if (start < 2 || start + 2 >= GROUPS) {
    for (unsigned i = 0; i < BANDS; i++, w += 32) {
      uint32_t gates = prv_mix(key ^ ((17 + i) * 0x85ebca77u));
      while (gates) {
        v ^= w[__builtin_ctz(gates)];
        gates &= gates - 1;
      }
    }
  } else {
    uint32_t gates = 0;
    for (unsigned i = 0; i < BANDS; i++, w += 32) {
      if (i % 3 == 0)
        gates = prv_mix(key ^ ((17 + i / 3) * 0x85ebca77u));
      unsigned a = gates & 31, b = ((gates >> 5) & 3) | (a & 28);
      v ^= w[a];
      if (a != b)
        v ^= w[b];
      gates >>= 10;
    }
  }
  return (uint16_t)v;
}

static int prv_source(unsigned slot, uint32_t cp) {
  const FreeInkFace *info = freeink__face(slot);
  if (prv_has(info, cp))
    return (int)slot;
  if (info && info->extension && prv_has(freeink__face(info->extension), cp))
    return info->extension;
  return -1;
}

int freeink__advance(unsigned face, uint32_t cp) {
  int slot = prv_source(face, cp);
  if (slot < 0)
    return -1;
  return prv_route(((uint32_t)slot << 21) | cp) & 63;
}

// Only the active group must be resident. The caller serializes this storage.
static uint16_t s_work[ROWS];

typedef struct {
  const uint16_t *weights;
  uint32_t key;
  unsigned used, half;
  uint32_t value, span;
  bool failed;
} Decoder;

static unsigned prv_byte(Decoder *d) {
  if (d->used++ & 1)
    return d->half & 255;
  if (d->used > 2 * ROWS) {
    d->failed = true;
    return 0;
  }
  uint32_t r = d->key;
  d->key += 0x85ebca77u;
  unsigned packet = 0;
  for (unsigned i = 0; i < 3; i++, r += 0xc2b2ae35u) {
    uint32_t u = prv_mix(r);
    packet ^= d->weights[u & 127] ^ d->weights[(u >> 7) & 127] ^ d->weights[(u >> 14) & 127];
    if (i < 2)
      packet ^= d->weights[(u >> 21) & 127];
  }
  d->half = packet;
  return packet >> 8;
}

static void prv_renorm(Decoder *d) {
  while (d->span < 1u << 24) {
    d->span <<= 8;
    d->value = (d->value << 8) | prv_byte(d);
  }
}

static int prv_metric(Decoder *d, const uint16_t *cdf) {
  uint32_t unit = d->span >> 12;
  unsigned lo = 0, hi = 31;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (d->value < cdf[mid] * unit)
      hi = mid;
    else
      lo = mid + 1;
  }
  unsigned start = lo ? cdf[lo - 1] : 0;
  d->value -= unit * start;
  d->span = unit * ((lo == 31 ? 4096 : cdf[lo]) - start);
  if (d->value >= d->span)
    d->failed = true;
  prv_renorm(d);
  if (lo == 31) {
    unit = d->span >> 8;
    lo = d->value / unit;
    if (lo > 255) {
      d->failed = true;
      return 0;
    }
    d->value -= lo * unit;
    d->span = unit;
    prv_renorm(d);
  }
  return lo & 1 ? -(int)((lo + 1) / 2) : (int)(lo / 2);
}

static inline unsigned prv_cell(Decoder *d, unsigned context) {
  uint32_t cut = (d->span >> 8) * s_p[context];
  unsigned ink = d->value >= cut;
  if (ink) {
    d->span = (d->span & ~255u) - cut;
    d->value -= cut;
  } else {
    d->span = cut;
  }
  if (d->value >= d->span)
    d->failed = true;
  if (d->span < (1u << 24)) {
    d->span <<= 8;
    d->value = (d->value << 8) | prv_byte(d);
  }
  return ink;
}

// Scanlines are packed without byte padding. Repeated stems cost one decision.
static bool prv_rows(Decoder *d, unsigned w, unsigned h, uint8_t *dest, bool tinted) {
  uint64_t row = 0, prior = 0;
  unsigned repeat = 0, offset = 0;
  for (unsigned y = 0; y < h; y++) {
    repeat = prv_cell(d, CONTEXTS + (row != 0) + 2 * repeat);
    uint64_t above = row;
    if (!repeat) {
      unsigned prefix = 0;
      row = 0;
      // Compile the predictor over its 11 input bits. Work one word at a time on Cortex-M.
      for (unsigned x = 0; x < w; x += 28) {
        uint32_t top = (uint32_t)((prior << 1) >> x);
        uint32_t middle = (uint32_t)((above << 2) >> x);
        unsigned n = w - x > 28 ? 28 : w - x;
        uint32_t block = 0;
        for (unsigned i = 0; i < n; i++) {
          unsigned context = ((top & 7) << 8) | ((middle & 31) << 3) | prefix;
          unsigned bit = prv_cell(d, context);
          prefix = ((prefix << 1) & 7) | bit;
          top >>= 1;
          middle >>= 1;
          block |= bit << i;
        }
        row |= (uint64_t)block << x;
      }
    }
    prior = above;
    if (tinted) {
      for (unsigned x = 0; x < w; x += 8) {
        uint8_t bits = (uint8_t)(row >> x);
        bits = ((bits & 0x55) << 1) | ((bits >> 1) & 0x55);
        bits = ((bits & 0x33) << 2) | ((bits >> 2) & 0x33);
        *dest++ = (uint8_t)((bits << 4) | (bits >> 4));
      }
      continue;
    }
    unsigned shift = offset & 7;
    uint64_t aligned = row << shift;
    uint8_t *p = dest + (offset >> 3);
    for (unsigned j = 0; j < w + shift; j += 8) {
      *p++ |= (uint8_t)aligned;
      aligned >>= 8;
    }
    offset += w;
  }
  return !d->failed;
}

#if FI_SYSTEM_COLOR
static unsigned prv_palette_byte(Decoder *d, unsigned mode) {
  unsigned prefix = 1;
  while (prefix < 256)
    prefix = 2 * prefix + prv_cell(d, COLOR_START + mode * 255 + prefix);
  return prefix - 256;
}

static bool prv_color(Decoder *d, const FreeInkMetrics *m, uint8_t *bitmap, size_t size) {
  if (prv_cell(d, COLOR_START)) {
    // Tinted emoji share the mono predictor. Pebble expects byte-aligned MSB-first rows.
    unsigned n = ((m->width + 7) / 8) * m->height;
    if (n + 4 > size)
      return false;
    bitmap[0] = 8;
    bitmap[1] = 0;
    bitmap[2] = n;
    bitmap[3] = n >> 8;
    return prv_rows(d, m->width, m->height, bitmap + 4, true);
  }
  uint8_t header[4];
  for (unsigned i = 0; i < 4; i++)
    header[i] = prv_palette_byte(d, 0);
  unsigned n = 4 + header[1] + header[2] + 256u * header[3];
  if (header[0] > 6 || header[1] > 16 || n > size)
    return false;
  memcpy(bitmap, header, 4);
  for (unsigned i = 4; i < n; i++)
    bitmap[i] = prv_palette_byte(d, i < 4u + header[1] ? 1 : 2 + (header[0] >> 2));
  return !d->failed;
}
#endif

bool freeink__decode(unsigned face, uint32_t cp, FreeInkMetrics *m, uint8_t *bitmap, size_t size) {
  int slot = prv_source(face, cp);
  if (!m || slot < 0)
    return false;
  const FreeInkFace *info = &s_fonts[slot];
  uint32_t key = ((uint32_t)slot << 21) | cp;
  unsigned route = prv_route(key);
  unsigned index = info->first + (route >> 6);
  if (index >= COUNT(s_seeds))
    return false;
  Decoder d = {.key = key ^ (s_seeds[index] * 0x9e3779b9u), .span = UINT32_MAX};
  if (index < FI_RESIDENT) {
    d.weights = s_local + index * ROWS;
  } else {
    if (!freeink__read((index - FI_RESIDENT) * sizeof(s_work), s_work, sizeof(s_work)))
      return false;
    d.weights = s_work;
  }
  m->advance = (int8_t)(route & 63);
  for (unsigned i = 0; i < 4; i++)
    d.value = (d.value << 8) | prv_byte(&d);
  int w = m->advance + prv_metric(&d, s_bounds);
  int x = prv_metric(&d, s_bounds + 31);
  int bottom = info->size + prv_metric(&d, s_bounds + 62);
  int y = info->size / 4 + prv_metric(&d, s_bounds + 93);
  int h = bottom - y;
  if ((unsigned)slot != face) {
    int delta = (int)s_fonts[face].size - info->size;
    y += (3 * delta + (delta < 0 ? -2 : 2)) / 4;
  }
  if (d.failed || w < 0 || w > 57 || h < 0 || h > 255 || x < INT8_MIN || x > INT8_MAX ||
      y < INT8_MIN || y > INT8_MAX || w * h > 8 * FI_MAX_BITMAP)
    return false;
  *m = (FreeInkMetrics){w, h, x, y, m->advance};
  if (!bitmap)
    return true;
#if FI_SYSTEM_COLOR
  if (info->color)
    return prv_color(&d, m, bitmap, size);
#endif
  unsigned bytes = ((w * h + 31) / 32) * 4;
  if (bytes > size)
    return false;
  memset(bitmap, 0, bytes);
  return !w || !h || prv_rows(&d, w, h, bitmap, false);
}
