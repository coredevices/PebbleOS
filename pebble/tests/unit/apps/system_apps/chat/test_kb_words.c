/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "kb_words.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/applib_resource.h>

// The shipped dictionary, read the way the watch reads its resource.
static uint8_t *s_dict;
static size_t s_dict_size;

ResHandle applib_resource_get_handle(uint32_t resource_id) {
  (void)resource_id;
  return (ResHandle)1;
}

size_t applib_resource_load_byte_range(ResHandle h, uint32_t start_offset, uint8_t *buffer,
                                       size_t num_bytes) {
  (void)h;
  if (start_offset >= s_dict_size) {
    return 0;
  }
  size_t n = s_dict_size - start_offset < num_bytes ? s_dict_size - start_offset : num_bytes;
  memcpy(buffer, s_dict + start_offset, n);
  return n;
}

void *app_malloc_check(size_t size) {
  return malloc(size);
}
void *app_calloc_check(size_t count, size_t size) {
  return calloc(count, size);
}
void *app_malloc(size_t size) {
  return malloc(size);
}
void app_free(void *ptr) {
  free(ptr);
}

// Key centres in the engine's units: 16 per key across, 16 per row.
static void key_xy(char c, int *x, int *y) {
  static const char *const rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
  for (int r = 0; r < 3; r++) {
    const char *p = strchr(rows[r], c);
    if (p) {
      *x = (2 * (int)(p - rows[r]) + r + (r == 2 ? 1 : 0)) * 8 + 8;
      *y = r * 16 + 8;
      return;
    }
  }
  pbl_test_fail("not a letter");
}

static uint8_t s_x[KB_WORD_MAX];
static uint8_t s_y[KB_WORD_MAX];

// Taps on the centres of `word`'s keys; returns the decoder's best word, or "" when typed stays.
static const char *decode(const char *typed, const char *tapped_on, int dx_last) {
  static char out[1][KB_WORD_MAX];
  int n = (int)strlen(tapped_on);
  for (int i = 0; i < n; i++) {
    int x;
    int y;
    key_xy(tapped_on[i], &x, &y);
    s_x[i] = (uint8_t)(x + (i == n - 1 ? dx_last : 0));
    s_y[i] = (uint8_t)y;
  }
  out[0][0] = '\0';
  return kb_words_taps(typed, s_x, s_y, n, out, 1) == 1 ? out[0] : "";
}

PBL_TEST_SETUP(kb_words) {
  FILE *f = fopen(KB_WORDS_RAW, "rb");
  pbl_test_assert(f != nullptr);
  fseek(f, 0, SEEK_END);
  s_dict_size = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  s_dict = malloc(s_dict_size);
  pbl_test_assert_eq(fread(s_dict, 1, s_dict_size, f), s_dict_size);
  fclose(f);
  kb_words_init();
}

PBL_TEST_TEARDOWN(kb_words) {
  kb_words_deinit();
  free(s_dict);
  s_dict = nullptr;
}

PBL_TEST(kb_words, centered_taps_keep_the_word) {
  // Words the taps hit squarely stay, even next to a more common word
  pbl_test_assert_str_eq(decode("gas", "gas", 0), "");
  pbl_test_assert_str_eq(decode("the", "the", 0), "");
  pbl_test_assert_str_eq(decode("im", "im", 0), "");
  // ... and the missing apostrophe is still fixed by autocorrect
  char fixed[KB_WORD_MAX];
  pbl_test_assert(kb_words_correct("im", fixed, sizeof(fixed)));
  pbl_test_assert_str_eq(fixed, "i'm");
}

PBL_TEST(kb_words, jittered_taps_are_corrected) {
  // The last tap just over the e/w boundary: typed "thw", meant "the"
  pbl_test_assert_str_eq(decode("thw", "the", -9), "the");
  // A word gives way when the taps fit a commoner word almost as well: g tapped at the h edge
  pbl_test_assert_str_eq(decode("gas", "gas", 0), "");
  s_x[0] = 103; // g is centred at 96, h at 112
  char out[1][KB_WORD_MAX];
  pbl_test_assert_eq(kb_words_taps("gas", s_x, s_y, 3, out, 1), 1);
  pbl_test_assert_str_eq(out[0], "has");
}

PBL_TEST(kb_words, unknown_names_stay) {
  pbl_test_assert_str_eq(decode("kaz", "kaz", 0), "");
  pbl_test_assert_str_eq(decode("qemu", "qemu", 0), "");
  pbl_test_assert_str_eq(decode("migi", "migi", 0), "");
  pbl_test_assert_str_eq(decode("tavi", "tavi", 2), "");
}

PBL_TEST(kb_words, word_length_limits) {
  char typed[KB_WORD_MAX + 1];
  memset(typed, 'a', sizeof(typed) - 1);
  typed[KB_WORD_MAX] = '\0';
  int ax;
  int ay;
  key_xy('a', &ax, &ay);
  memset(s_x, ax, sizeof(s_x));
  memset(s_y, ay, sizeof(s_y));
  char out[1][KB_WORD_MAX];
  typed[KB_WORD_MAX - 1] = '\0'; // the longest word that fits
  pbl_test_assert_eq(kb_words_taps(typed, s_x, s_y, KB_WORD_MAX - 1, out, 1), 0);
  typed[KB_WORD_MAX - 1] = 'a'; // one more does not
  pbl_test_assert_eq(kb_words_taps(typed, s_x, s_y, KB_WORD_MAX, out, 1), 0);
  // The tap count must match the typed word
  pbl_test_assert_eq(kb_words_taps("the", s_x, s_y, 2, out, 1), 0);
}

static const char *swipe(const char *keys, const uint8_t *xs, const uint8_t *ys, int n) {
  static char out[1][KB_WORD_MAX];
  out[0][0] = '\0';
  return kb_words_swipe(keys, xs, ys, n, out, 1) == 1 ? out[0] : "";
}

// Points on the key centres of `letters`; returns how many.
static int centres(const char *letters, uint8_t *xs, uint8_t *ys) {
  int n = (int)strlen(letters);
  for (int i = 0; i < n; i++) {
    int x;
    int y;
    key_xy(letters[i], &x, &y);
    xs[i] = (uint8_t)x;
    ys[i] = (uint8_t)y;
  }
  return n;
}

PBL_TEST(kb_words, clean_swipe) {
  uint8_t xs[16];
  uint8_t ys[16];
  pbl_test_assert_str_eq(swipe("the", xs, ys, centres("the", xs, ys)), "the");
  pbl_test_assert_str_eq(swipe("the", nullptr, nullptr, 0), "the");
  // Ends on k, not l: "all" fits the same straight line once stretched
  pbl_test_assert_str_eq(swipe("ask", xs, ys, centres("ask", xs, ys)), "ask");
  // The finger slides on above the top row before lifting; the last key crossed stays e
  int n = centres("because", xs, ys);
  xs[n] = 40;
  ys[n++] = 0;
  xs[n] = 0;
  ys[n++] = 0;
  pbl_test_assert_str_eq(swipe("because", xs, ys, n), "because");
}

PBL_TEST(kb_words, squashed_real_swipes) {
  // Swipes from a watch: short of the edges and the top row, the start often a row low
  static const struct {
    const char *word;
    const char *keys;
    int n;
    uint8_t x[64];
    uint8_t y[64];
  } traces[] = {
    {"love",
     "kijhbvcfd",
     23,
     {135, 132, 128, 124, 120, 115, 111, 108, 104, 101, 97, 93,
      88,  84,  80,  76,  72,  68,  65,  62,  57,  53,  49},
     {23, 19, 16, 14, 16, 18, 21, 24, 29, 32, 34, 36, 38, 38, 38, 37, 34, 32, 29, 26, 24, 22, 19}},
    {"really",
     "rewsedrftgyhujijuhyg",
     39,
     {62, 57, 53, 49,  44,  40,  36,  32,  30,  35,  39,  43,  48,  53,  57, 62, 66, 71, 75, 80,
      84, 88, 94, 100, 105, 109, 115, 120, 124, 120, 116, 111, 106, 102, 98, 93, 88, 84, 80},
     {11, 11, 11, 11, 11, 11, 11, 12, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
      16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16}},
    {"thanks",
     "tgfdcvbnbvcfd",
     43,
     {73, 76, 80, 84,  79,  75,  71,  67,  63, 58, 53, 48, 44, 48, 52, 57, 62, 66, 71, 76, 80, 84,
      88, 93, 97, 101, 106, 110, 105, 101, 97, 93, 88, 84, 80, 75, 71, 67, 63, 59, 54, 49, 44},
     {12, 15, 17, 20, 21, 22, 22, 22, 22, 22, 22, 22, 22, 26, 29, 33, 35, 37, 38, 40, 40, 40,
      40, 40, 38, 37, 37, 37, 35, 35, 35, 34, 34, 34, 34, 34, 34, 34, 33, 32, 31, 29, 29}},
    {"coffee",
     "cvghjhgfd",
     29,
     {63,  67, 72, 75, 80, 84, 88, 92, 97, 102, 106, 110, 114, 110, 106,
      102, 97, 93, 89, 84, 80, 76, 72, 68, 64,  59,  56,  52,  48},
     {47, 43, 40, 37, 34, 31, 28, 25, 23, 21, 18, 18, 18, 18, 18,
      18, 19, 19, 20, 21, 23, 24, 27, 29, 26, 23, 20, 18, 16}},
    {"work",
     "ertyuiuytyhj",
     41,
     {33,  38,  43,  48, 53, 57, 63, 69, 75, 80, 84, 89, 95, 101, 106, 111, 115, 120, 124, 120, 115,
      111, 106, 102, 98, 93, 89, 84, 80, 75, 71, 67, 71, 76, 81,  86,  91,  96,  102, 106, 111},
     {11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
      11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 13, 15, 16, 17, 18, 20, 21}},
  };
  for (size_t i = 0; i < sizeof(traces) / sizeof(traces[0]); i++) {
    pbl_test_assert_str_eq(swipe(traces[i].keys, traces[i].x, traces[i].y, traces[i].n),
                           traces[i].word);
  }
}
