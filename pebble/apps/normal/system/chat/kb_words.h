/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
// Adapted from Eric's Pebblegram system app.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KB_WORD_MAX 24

void kb_words_init(void);   // cheap; the dictionary index is read lazily on first use
void kb_words_deinit(void); // frees everything

// Completions for the word being typed (lowercase ASCII prefix, may be ""), best first.
// Words equal to the prefix are not returned. Returns count (<= max, at most 12).
int kb_words_complete(const char *prefix, char out[][KB_WORD_MAX], int max);

// For a word the user just finished typing: true and writes a correction if it is
// almost certainly a typo of a common word (input/output lowercase).
bool kb_words_correct(const char *word, char *out, size_t out_size);

// Swipe typing: `keys` is the lowercase sequence of letter keys the finger passed over in order
// (consecutive duplicates removed; first and last are where the finger went down/up).
// xs/ys (may be nullptr) are npts points of the actual finger path in keyboard units: x = 8 per
// half key across the 20-unit row (0..160), y = 16 per letter row from the top row (0..47).
// Best candidates first. Returns count (<= max, at most 12).
int kb_words_swipe(const char *keys, const uint8_t *xs, const uint8_t *ys, int npts,
                   char out[][KB_WORD_MAX], int max);

// Tap typing: the word whose letters best fit n taps (finger positions in the same units as a
// swipe's), weighing how far each tap is from its letter against how common the word is.
// `typed` (lowercase, the keys hit) is kept when it is not a word but the taps fit it better
// than any word, so names survive. A typed word gives way only when the taps fit the other word
// almost as well; a non-word missing an apostrophe (im) is left to kb_words_correct.
// Only words of n letters. Best first; 0 when typed stays.
int kb_words_taps(const char *typed, const uint8_t *xs, const uint8_t *ys, int n,
                  char out[][KB_WORD_MAX], int max);
