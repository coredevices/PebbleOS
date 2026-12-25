/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
// Adapted from Eric's Pebblegram system app.

#include "kb_words.h"

#ifdef CONFIG_TOUCH
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/applib_resource.h>
#ifndef RESOURCE_ID_CHAT_KB_WORDS
#include <resource/resource_ids.auto.h>
#endif
// Buckets are (first letter, second-char slot),
// 26 * 28 of them, each sorted and prefix-shared. Everything is streamed from the resource in
// small chunks, so the idle footprint is two words and each call uses one small heap block.

#define NBUCK       728
#define IDX_BASE    4
#define MAX_RESULTS 12
#define RD_BUF      256
#define SW_MAXKEYS  40

static ResHandle s_res;
static int8_t s_state; // 0 = not checked, 1 = usable, -1 = missing or bad

// ---- keyboard geometry (QWERTY, units of 1/16 key) ----

static const uint8_t QIDX[26] = {10, 23, 21, 12, 2, 13, 14, 15, 7,  16, 17, 18, 25,
                                 24, 8,  9,  0,  3, 11, 4,  6,  22, 1,  20, 5,  19};

static void key_center(char c, int *x, int *y) {
  int i = QIDX[c - 'a'];
  int x2, row;
  if (i < 10) {
    row = 0;
    x2 = 2 * i;
  } else if (i < 19) {
    row = 1;
    x2 = 1 + 2 * (i - 10);
  } else {
    row = 2;
    x2 = 3 + 2 * (i - 19);
  }
  *x = x2 * 8 + 8;
  *y = row * 16 + 8;
}

static bool keys_adjacent(char a, char b) {
  if (a < 'a' || a > 'z' || b < 'a' || b > 'z')
    return false;
  int ax, ay, bx, by;
  key_center(a, &ax, &ay);
  key_center(b, &bx, &by);
  int dx = ax - bx, dy = ay - by;
  return dx * dx + dy * dy < 656; // within 1.6 keys
}

// ---- resource access ----

typedef struct {
  uint32_t pos, end;
  uint16_t bp, bl;
  uint8_t buf[RD_BUF];
} Rd;

typedef struct {
  char w[KB_WORD_MAX + 1];
  uint8_t len, fq;
} Ent;

static bool dict_ready(void) {
  if (s_state == 0) {
    uint8_t m[4];
    s_res = applib_resource_get_handle(RESOURCE_ID_CHAT_KB_WORDS);
    s_state = (s_res && applib_resource_load_byte_range(s_res, 0, m, 4) == 4 && m[0] == 'K' &&
               m[1] == 'B' && m[2] == 'W' && m[3] == '1')
                  ? 1
                  : -1;
  }
  return s_state > 0;
}

static bool idx_get(int i, uint32_t *v) {
  uint8_t b[4];
  if (applib_resource_load_byte_range(s_res, IDX_BASE + 4 * i, b, 4) != 4)
    return false;
  *v = b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24);
  return true;
}

// Open a reader over buckets [first, last) .
static bool rd_open(Rd *r, int first, int last) {
  uint32_t a, b;
  if (!idx_get(first, &a) || !idx_get(last, &b))
    return false;
  r->pos = a;
  r->end = b;
  r->bp = r->bl = 0;
  return a < b;
}

static int rd_byte(Rd *r) {
  if (r->bp >= r->bl) {
    if (r->pos >= r->end)
      return -1;
    uint32_t n = r->end - r->pos;
    if (n > RD_BUF)
      n = RD_BUF;
    size_t got = applib_resource_load_byte_range(s_res, r->pos, r->buf, n);
    if (got == 0)
      return -1;
    r->pos += got;
    r->bl = (uint16_t)got;
    r->bp = 0;
  }
  return r->buf[r->bp++];
}

static bool rd_next(Rd *r, Ent *e) {
  int s = rd_byte(r);
  if (s < 0 || s > e->len)
    return false;
  int len = s;
  for (;;) {
    int c = rd_byte(r);
    if (c < 0 || len >= KB_WORD_MAX - 1)
      return false;
    e->w[len++] = (char)(c & 0x7f);
    if (c & 0x80)
      break;
  }
  int f = rd_byte(r);
  if (f < 0)
    return false;
  e->w[len] = 0;
  e->len = (uint8_t)len;
  e->fq = (uint8_t)f;
  return true;
}

static int slot_of(const char *w) { // second-char slot of a word/prefix, -1 if invalid
  char c = w[1];
  if (c == 0)
    return 0;
  if (c == '\'')
    return 1;
  if (c >= 'a' && c <= 'z')
    return 2 + (c - 'a');
  return -1;
}

static bool valid_chars(const char *w, int len) {
  for (int i = 0; i < len; i++) {
    char c = w[i];
    if (!((c >= 'a' && c <= 'z') || (c == '\'' && i > 0)))
      return false;
  }
  return true;
}

static bool open_first_letter(Rd *r, char c) {
  return rd_open(r, (c - 'a') * 28, (c - 'a' + 1) * 28);
}

// ---- ranked short lists ----

typedef struct {
  char w[KB_WORD_MAX];
  int16_t s;
  uint8_t fq;
} Item;

static void list_add(Item *t, int *n, int cap, const char *w, int s, int fq) {
  if (*n == cap && s <= t[cap - 1].s)
    return;
  int i = *n < cap ? (*n)++ : cap - 1;
  while (i > 0 && t[i - 1].s < s) {
    t[i] = t[i - 1];
    i--;
  }
  strncpy(t[i].w, w, KB_WORD_MAX - 1);
  t[i].w[KB_WORD_MAX - 1] = 0;
  t[i].s = (int16_t)s;
  t[i].fq = (uint8_t)fq;
}

// ---- public API ----

void kb_words_init(void) {
  s_state = 0;
  s_res = nullptr;
}

void kb_words_deinit(void) {
  s_state = 0;
  s_res = nullptr;
}

static const char *const STARTERS[] = {"i",   "the", "you", "it", "we", "to",
                                       "and", "a",   "my",  "so", "ok", "thanks"};

typedef struct {
  Rd rd;
  Ent e;
  Item top[MAX_RESULTS];
} CompleteCtx;

int kb_words_complete(const char *prefix, char out[][KB_WORD_MAX], int max) {
  if (!prefix || !out || max <= 0)
    return 0;
  if (max > MAX_RESULTS)
    max = MAX_RESULTS;
  int plen = (int)strlen(prefix);
  if (plen == 0) {
    int n = (int)(sizeof STARTERS / sizeof *STARTERS);
    if (n > max)
      n = max;
    for (int i = 0; i < n; i++)
      strcpy(out[i], STARTERS[i]);
    return n;
  }
  if (plen >= KB_WORD_MAX - 1 || !valid_chars(prefix, plen) || !dict_ready())
    return 0;
  CompleteCtx *c = app_malloc(sizeof *c);
  if (!c)
    return 0;
  int n = 0;
  int first = (prefix[0] - 'a') * 28;
  bool ok;
  if (plen == 1) {
    ok = rd_open(&c->rd, first, first + 28);
  } else {
    int sl = slot_of(prefix);
    ok = sl >= 0 && rd_open(&c->rd, first + sl, first + sl + 1);
  }
  if (ok) {
    c->e.len = 0;
    while (rd_next(&c->rd, &c->e)) {
      int m = c->e.len < plen ? c->e.len : plen;
      int cmp = memcmp(c->e.w, prefix, m);
      if (cmp > 0)
        break;
      if (cmp < 0 || c->e.len <= plen || c->e.fq == 0)
        continue;
      list_add(c->top, &n, max, c->e.w, c->e.fq * 16 - c->e.len, c->e.fq);
    }
  }
  for (int i = 0; i < n; i++)
    strcpy(out[i], c->top[i].w);
  app_free(c);
  return n;
}

// Exact lookup. Returns frequency (0 = known but never suggested) or -1 if absent.
static int lookup(Rd *rd, Ent *e, const char *w, int len) {
  int sl = slot_of(w);
  if (sl < 0)
    return -1;
  int b = (w[0] - 'a') * 28 + sl;
  if (!rd_open(rd, b, b + 1))
    return -1;
  e->len = 0;
  while (rd_next(rd, e)) {
    int cmp = strcmp(e->w, w);
    if (cmp == 0)
      return e->fq;
    if (cmp > 0)
      break;
  }
  (void)len;
  return -1;
}

// Cost (tenths of an edit) of the typed word missing dictionary char b[k], or having extra char
// a[k].
static int ins_cost(const char *b, int lb, int k) {
  if (b[k] == '\'')
    return 1;
  if ((k > 0 && b[k - 1] == b[k]) || (k + 1 < lb && b[k + 1] == b[k]))
    return 5;
  return 10;
}

static int del_cost(const char *a, int la, int k) {
  return ((k > 0 && a[k - 1] == a[k]) || (k + 1 < la && a[k + 1] == a[k])) ? 5 : 10;
}

// Weighted Damerau-Levenshtein (costs in tenths of an edit): typed `a` -> dictionary word `b`.
// Returns a value > limit when it exceeds it.
static int edit_cost(const char *a, int la, const char *b, int lb, int limit) {
  uint8_t rows[3][KB_WORD_MAX + 1];
  uint8_t *p2 = rows[0], *p1 = rows[1], *cur = rows[2];
  for (int j = 0; j <= lb; j++) {
    int c = 0;
    for (int k = 0; k < j; k++)
      c += ins_cost(b, lb, k);
    p1[j] = (uint8_t)(c > 250 ? 250 : c);
  }
  for (int i = 1; i <= la; i++) {
    cur[0] = (uint8_t)(p1[0] + del_cost(a, la, i - 1));
    int rmin = cur[0];
    for (int j = 1; j <= lb; j++) {
      int sub = a[i - 1] == b[j - 1] ? 0 : (keys_adjacent(a[i - 1], b[j - 1]) ? 6 : 10);
      int v = p1[j - 1] + sub;
      int d = p1[j] + del_cost(a, la, i - 1);
      if (d < v)
        v = d;
      int ins = cur[j - 1] + ins_cost(b, lb, j - 1);
      if (ins < v)
        v = ins;
      if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
        int t = p2[j - 2] + 8;
        if (t < v)
          v = t;
      }
      if (v > 250)
        v = 250;
      cur[j] = (uint8_t)v;
      if (v < rmin)
        rmin = v;
    }
    if (rmin > limit)
      return 250;
    uint8_t *tmp = p2;
    p2 = p1;
    p1 = cur;
    cur = tmp;
  }
  return p1[lb];
}

typedef struct {
  Rd rd;
  Ent e;
} CorrectCtx;

bool kb_words_correct(const char *word, char *out, size_t out_size) {
  if (!word || !out || out_size == 0)
    return false;
  int la = (int)strlen(word);
  if (la < 2 || la >= KB_WORD_MAX - 2 || !valid_chars(word, la) || strchr(word, '\'') ||
      !dict_ready())
    return false;
  CorrectCtx *c = app_malloc(sizeof *c);
  if (!c)
    return false;
  bool result = false;
  if (lookup(&c->rd, &c->e, word, la) < 0) {
    int limit = la >= 8 ? 20 : 10;
    int maxdiff = la >= 8 ? 2 : 1;
    int best = -9999, second = -9999, bestfq = 0;
    char bw[KB_WORD_MAX] = "";
    // Same first letter; plus the bucket of a transposed first pair ("hte" -> "the").
    for (int pass = 0; pass < 2; pass++) {
      bool ok;
      if (pass == 0) {
        ok = open_first_letter(&c->rd, word[0]);
      } else {
        char sw[3] = {word[1], word[0], 0};
        int sl = slot_of(sw);
        ok = word[0] != word[1] && sl >= 0 &&
             rd_open(&c->rd, (sw[0] - 'a') * 28 + sl, (sw[0] - 'a') * 28 + sl + 1);
      }
      if (!ok)
        continue;
      c->e.len = 0;
      while (rd_next(&c->rd, &c->e)) {
        int diff = c->e.len - la;
        if (c->e.fq == 0 || diff > maxdiff || diff < -maxdiff)
          continue;
        int cost = edit_cost(word, la, c->e.w, c->e.len, limit);
        if (cost > limit || (la <= 2 && cost > 5) || (la == 3 && cost > 8))
          continue;
        // A missing apostrophe (dont -> don't) is as good as certain: those typos are not in the
        // list.
        int score = (int)c->e.fq - cost * 4 + (cost <= 2 ? 1000 : 0);
        if (score > best) {
          second = best;
          best = score;
          bestfq = c->e.fq;
          strcpy(bw, c->e.w);
        } else if (score > second) {
          second = score;
        }
      }
    }
    if (best > -9999 && bestfq >= 90 && best - second >= 20 && strlen(bw) < out_size) {
      strcpy(out, bw);
      result = true;
    }
  }
  app_free(c);
  return result;
}

// ---- swipe typing ----
// Shape matching, made for sloppy fingers on a small screen: the finger path and each candidate
// word's ideal path (centres of its letters) are both resampled to SW_N evenly spaced points.
// Real swipes come out squashed (short of the edges, partway into the top row), so the word path
// is first scaled and shifted per axis to fit the trace by least squares, within limits, and the
// score adds the mean distance left, a cost for the scale and shift used, a cost for a path
// length unlike the trace's, minus the word's frequency. Lowest wins.
// All in 1/16 engine units (SW_Q).

#define SW_N      24  // resampled points per path
#define SW_Q      16  // sub-units per engine unit
#define SW_EW     3   // the first and last points (finger down / up) count this many times
#define SW_START  28  // the word's first / last key centre must be this close to the
#define SW_END    36  // trace's first / last point
#define SW_SMIN   192 // scale limits, 1/256
#define SW_SMAX   269
#define SW_OFF    8   // shift limit
#define SW_KEY0   128 // bonus when the word starts on the first key crossed
#define SW_KEY1   256 // ... and when it ends on the last
#define SW_MAXPTS 64

typedef struct {
  Rd rd;
  Ent e;
  Item top[MAX_RESULTS];
  int16_t tx[SW_N], ty[SW_N]; // resampled trace
  int16_t wx[SW_N], wy[SW_N]; // resampled word path
  int px[SW_MAXPTS], py[SW_MAXPTS], seg[SW_MAXPTS];
} SwipeCtx;

static int resample(const int *x, const int *y, int n, int *seg, int16_t *ox, int16_t *oy);

// Fills c->px/py with the centres of letters l[0..m) and resamples them into wx/wy.
static int word_path(SwipeCtx *c, const char *l, int m) {
  for (int i = 0; i < m; i++) {
    key_center(l[i], &c->px[i], &c->py[i]);
    c->px[i] *= SW_Q;
    c->py[i] *= SW_Q;
  }
  return resample(c->px, c->py, m, c->seg, c->wx, c->wy);
}

static int isqrt(int v) {
  int r = 0, b = 1 << 30;
  while (b > v)
    b >>= 2;
  while (b) {
    if (v >= r + b) {
      v -= r + b;
      r = (r >> 1) + b;
    } else
      r >>= 1;
    b >>= 2;
  }
  return r;
}

// Natural log of v > 0, in 1/256.
static int ln_q8(int v) {
  static const uint16_t LOG2[17] = {0,   22,  44,  63,  82,  100, 118, 134, 150,
                                    165, 179, 193, 207, 220, 232, 244, 256};
  int k = 0;
  while ((v >> k) > 1)
    k++;
  int m = k >= 8 ? v >> (k - 8) : v << (8 - k); // 256..511
  int f = m - 256, i = f >> 4;
  int l2 = k * 256 + LOG2[i] + (LOG2[i + 1] - LOG2[i]) * (f & 15) / 16;
  return l2 * 177 / 256;
}

// Resamples the polyline x/y[0..n) to SW_N evenly spaced points. Returns its length.
static int resample(const int *x, const int *y, int n, int *seg, int16_t *ox, int16_t *oy) {
  int total = 0;
  for (int i = 1; i < n; i++) {
    int dx = x[i] - x[i - 1], dy = y[i] - y[i - 1];
    seg[i] = isqrt(dx * dx + dy * dy);
    total += seg[i];
  }
  int i = 1, done = 0; // done = length of the segments before segment i
  for (int p = 0; p < SW_N; p++) {
    int want = total * p / (SW_N - 1);
    while (i < n - 1 && done + seg[i] < want)
      done += seg[i++];
    if (n < 2 || seg[i] == 0) {
      ox[p] = (int16_t)x[n < 2 ? 0 : i];
      oy[p] = (int16_t)y[n < 2 ? 0 : i];
      continue;
    }
    int t = want - done;
    if (t > seg[i])
      t = seg[i];
    ox[p] = (int16_t)(x[i - 1] + (x[i] - x[i - 1]) * t / seg[i]);
    oy[p] = (int16_t)(y[i - 1] + (y[i] - y[i - 1]) * t / seg[i]);
  }
  return total;
}

// Least-squares scale (1/256, clamped) of w about its mean to fit t; *off gets the mean shift.
static int fit_axis(const int16_t *w, const int16_t *t, int st, int *mean, int *off) {
  int sw = 0, sww = 0, swt = 0;
  for (int p = 0; p < SW_N; p++) {
    sw += w[p];
    sww += w[p] * w[p];
    swt += w[p] * t[p];
  }
  *mean = sw / SW_N;
  int o = (st - sw) / SW_N;
  *off = o < -SW_OFF * SW_Q ? -SW_OFF * SW_Q : o > SW_OFF * SW_Q ? SW_OFF * SW_Q : o;
  int64_t var = (int64_t)SW_N * sww - (int64_t)sw * sw;
  if (var < SW_N * SW_Q * SW_Q)
    return 256;
  int64_t s = ((int64_t)SW_N * swt - (int64_t)sw * st) * 256 / var;
  return s < SW_SMIN ? SW_SMIN : s > SW_SMAX ? SW_SMAX : (int)s;
}

static int dist_sq(int x0, int y0, int x1, int y1) {
  return (x0 - x1) * (x0 - x1) + (y0 - y1) * (y0 - y1);
}

// Within a quarter key of key k (points closer than that to the last one are not recorded).
static bool near_key(char k, int x, int y) {
  int kx, ky;
  key_center(k, &kx, &ky);
  return abs(x - kx) <= 12 && abs(y - ky) <= 12;
}

int kb_words_swipe(const char *keys, const uint8_t *xs, const uint8_t *ys, int npts,
                   char out[][KB_WORD_MAX], int max) {
  if (!keys || !out || max <= 0)
    return 0;
  if (max > MAX_RESULTS)
    max = MAX_RESULTS;
  int n = (int)strlen(keys);
  if (n < 2 || n > SW_MAXKEYS || !dict_ready())
    return 0;
  for (int i = 0; i < n; i++)
    if (keys[i] < 'a' || keys[i] > 'z')
      return 0;
  SwipeCtx *c = app_malloc(sizeof *c);
  if (!c)
    return 0;
  // The trace: the real finger path when given, else the centres of the keys crossed.
  if (xs && ys && npts >= 2) {
    if (npts > SW_MAXPTS)
      npts = SW_MAXPTS;
    // Drop samples from before the first key crossed or after the last, e.g. off the letter rows.
    int a = 0, b = npts - 1;
    while (a < b && !near_key(keys[0], xs[a], ys[a]))
      a++;
    while (b > a && !near_key(keys[n - 1], xs[b], ys[b]))
      b--;
    if (a == b) {
      a = 0;
      b = npts - 1;
    }
    npts = b - a + 1;
    for (int i = 0; i < npts; i++) {
      c->px[i] = xs[a + i];
      c->py[i] = ys[a + i];
    }
  } else {
    npts = n;
    for (int i = 0; i < n; i++)
      key_center(keys[i], &c->px[i], &c->py[i]);
  }
  for (int i = 0; i < npts; i++) {
    c->px[i] *= SW_Q;
    c->py[i] *= SW_Q;
  }
  int tlen = resample(c->px, c->py, npts, c->seg, c->tx, c->ty);
  int ln_t = ln_q8(tlen > 0 ? tlen : 1) + 27; // + ln(1 / 0.9): traces run a little short
  int stx = 0, sty = 0;
  for (int p = 0; p < SW_N; p++) {
    stx += c->tx[p];
    sty += c->ty[p];
  }
  int t0x = c->tx[0], t0y = c->ty[0], t1x = c->tx[SW_N - 1], t1y = c->ty[SW_N - 1];
  int np = 0;
  for (char f = 'a'; f <= 'z'; f++) {
    int kx, ky;
    key_center(f, &kx, &ky);
    if (dist_sq(kx * SW_Q, ky * SW_Q, t0x, t0y) > SW_START * SW_START * SW_Q * SW_Q ||
        !open_first_letter(&c->rd, f))
      continue;
    c->e.len = 0;
    while (rd_next(&c->rd, &c->e)) {
      if (c->e.fq == 0)
        continue;
      // Letters of the word without apostrophes and doubled letters.
      char l[KB_WORD_MAX];
      int m = 0;
      for (int i = 0; i < c->e.len; i++) {
        char ch = c->e.w[i];
        if (ch == '\'' || (m > 0 && l[m - 1] == ch))
          continue;
        l[m++] = ch;
      }
      if (m < 2)
        continue;
      key_center(l[m - 1], &kx, &ky);
      if (dist_sq(kx * SW_Q, ky * SW_Q, t1x, t1y) > SW_END * SW_END * SW_Q * SW_Q)
        continue;
      // A path far shorter or longer than the trace is a different word: skip the fit.
      int wl = 0;
      for (int i = 1; i < m; i++) {
        int ax, ay;
        key_center(l[i - 1], &ax, &ay);
        key_center(l[i], &kx, &ky);
        int dx = abs(kx - ax), dy = abs(ky - ay);
        wl += dx > dy ? dx + dy * 3 / 8 : dy + dx * 3 / 8;
      }
      wl *= SW_Q;
      if (wl > 2 * tlen + 16 * SW_Q || 2 * wl < tlen - 96 * SW_Q)
        continue;
      int lr = ln_t - ln_q8(word_path(c, l, m));
      int mx, my, ox, oy;
      int sx = fit_axis(c->wx, c->tx, stx, &mx, &ox);
      int sy = fit_axis(c->wy, c->ty, sty, &my, &oy);
      int sum = 0;
      for (int p = 0; p < SW_N; p++) {
        int dx = mx + ox + (c->wx[p] - mx) * sx / 256 - c->tx[p];
        int dy = my + oy + (c->wy[p] - my) * sy / 256 - c->ty[p];
        if (dx < 0)
          dx = -dx;
        if (dy < 0)
          dy = -dy;
        int d = dx > dy ? dx + dy * 3 / 8 : dy + dx * 3 / 8; // close to the true distance
        sum += (p == 0 || p == SW_N - 1) ? d * SW_EW : d;
      }
      if (lr < 0)
        lr = -lr;
      if (ox < 0)
        ox = -ox;
      if (oy < 0)
        oy = -oy;
      // In 1/16, lowest best: 12 per unit of distance, 200 per unit of squared scale change,
      // 1 per unit of shift, 20 per unit of |ln(length ratio)|, minus fq / 2.
      int score = 12 * sum / (SW_N + 2 * SW_EW - 2) +
                  ((256 - sx) * (256 - sx) + (256 - sy) * (256 - sy)) * 25 / 512 + ox + oy +
                  lr * 5 / 4 - c->e.fq * 8 - (l[0] == keys[0] ? SW_KEY0 : 0) -
                  (l[m - 1] == keys[n - 1] ? SW_KEY1 : 0);
      if (score > 32767)
        score = 32767;
      list_add(c->top, &np, MAX_RESULTS, c->e.w, -score, c->e.fq);
    }
  }
  if (np > max)
    np = max;
  for (int i = 0; i < np; i++)
    strcpy(out[i], c->top[i].w);
  app_free(c);
  return np;
}

// ---- tap typing ----
// Each tap is a noisy look at one letter: a word's score is its frequency minus, per tap, the
// squared distance from the tap to that letter's key centre. TAP_PENALTY puts a tap one key off
// at about 50 fq, so a neighbour wins only for a word some 20x as common.

#define TAP_PENALTY 5   // squared 1/16-key units per fq point
#define TAP_FAR     576 // a tap 1.5 keys from the letter: not this word
#define TAP_OOV_FQ  60  // what a typed non-word is worth: names typed cleanly stay
#define TAP_NEAR    192 // a typed word gives way only to a word the taps fit almost as well

// Squared distance of the taps from the letters of w, or -1 if a tap is far from its letter.
static int tap_cost(const char *w, const uint8_t *xs, const uint8_t *ys, int n) {
  int cost = 0;
  for (int i = 0; i < n; i++) {
    if (w[i] < 'a' || w[i] > 'z')
      return -1;
    int kx, ky;
    key_center(w[i], &kx, &ky);
    int dx = kx - xs[i], dy = ky - ys[i];
    int d2 = dx * dx + dy * dy;
    if (d2 > TAP_FAR)
      return -1;
    cost += d2;
  }
  return cost;
}

// dont -> don't, im -> i'm: left to kb_words_correct.
static bool missing_apostrophe(CorrectCtx *c, const char *typed, int n) {
  char w[KB_WORD_MAX + 1];
  for (int i = 1; i < n; i++) {
    memcpy(w, typed, i);
    w[i] = '\'';
    memcpy(w + i + 1, typed + i, n - i + 1);
    if (lookup(&c->rd, &c->e, w, n + 1) >= 0)
      return true;
  }
  return false;
}

int kb_words_taps(const char *typed, const uint8_t *xs, const uint8_t *ys, int n,
                  char out[][KB_WORD_MAX], int max) {
  if (!typed || !xs || !ys || !out || max <= 0 || n < 1 || n >= KB_WORD_MAX ||
      (int)strlen(typed) != n || !dict_ready())
    return 0;
  if (max > MAX_RESULTS)
    max = MAX_RESULTS;
  CorrectCtx *c = app_malloc(sizeof *c);
  if (!c)
    return 0;
  Item top[MAX_RESULTS];
  int np = 0;
  for (char f = 'a'; f <= 'z'; f++) {
    int fx, fy;
    key_center(f, &fx, &fy);
    int dx0 = fx - xs[0], dy0 = fy - ys[0];
    if (dx0 * dx0 + dy0 * dy0 > TAP_FAR || !open_first_letter(&c->rd, f))
      continue;
    c->e.len = 0;
    while (rd_next(&c->rd, &c->e)) {
      if (c->e.fq == 0 || c->e.len != n)
        continue;
      int cost = tap_cost(c->e.w, xs, ys, n);
      if (cost >= 0) {
        list_add(top, &np, MAX_RESULTS, c->e.w, (int)c->e.fq - cost / TAP_PENALTY, c->e.fq);
      }
    }
  }
  int typed_cost = tap_cost(typed, xs, ys, n);
  bool known = lookup(&c->rd, &c->e, typed, n) >= 0;
  int k = 0;
  if (typed_cost >= 0 && (known || !missing_apostrophe(c, typed, n))) {
    for (int i = 0; i < np && k < max; i++) {
      if (strcmp(top[i].w, typed) == 0)
        break; // the keys hit fit best
      if (known && tap_cost(top[i].w, xs, ys, n) - typed_cost >= TAP_NEAR)
        continue;
      if (!known && top[i].s <= TAP_OOV_FQ - typed_cost / TAP_PENALTY)
        break;
      strcpy(out[k++], top[i].w);
    }
  }
  np = k;
  app_free(c);
  return np;
}

#endif
