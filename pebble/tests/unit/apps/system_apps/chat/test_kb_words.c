/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "kb_words.h"

#include <pebble/applib/applib_resource.h>

#include <pbl_test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void *app_malloc_check(size_t size) { return malloc(size); }
void *app_calloc_check(size_t count, size_t size) { return calloc(count, size); }
void *app_malloc(size_t size) { return malloc(size); }
void app_free(void *ptr) { free(ptr); }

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
  s_x[0] = 103;  // g is centred at 96, h at 112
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
  typed[KB_WORD_MAX - 1] = '\0';  // the longest word that fits
  pbl_test_assert_eq(kb_words_taps(typed, s_x, s_y, KB_WORD_MAX - 1, out, 1), 0);
  typed[KB_WORD_MAX - 1] = 'a';  // one more does not
  pbl_test_assert_eq(kb_words_taps(typed, s_x, s_y, KB_WORD_MAX, out, 1), 0);
  // The tap count must match the typed word
  pbl_test_assert_eq(kb_words_taps("the", s_x, s_y, 2, out, 1), 0);
}
