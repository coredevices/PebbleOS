/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "kb_words.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the touch keyboard does to the end of a draft: corrections, capitals and spaces.
typedef struct {
  char *text;
  size_t size;
  bool shift, caps, symbols;
  // A message being edited has no automatic capitals.
  bool editing;

  // Shown above the keys. The first corrections of them are the watch's own.
  char words[3][KB_WORD_MAX];
  int suggestions, corrections;
  // The word that they're for, and its case.
  int word_start;
  char style[KB_WORD_MAX];
  // Lowercase, or empty if there's no need to ask the phone for more words.
  char prefix[KB_WORD_MAX];

  // Where each letter of the word was tapped, in the units of kb_words.
  uint8_t tap_x[KB_WORD_MAX], tap_y[KB_WORD_MAX], taps;
  // The last word was corrected, to this length. The first suggestion is what was typed.
  bool undo;
  int undo_len;
  // The last word was swiped, after this much text.
  bool swiped;
  int swipe_start;
  // The length of the text if it ends with a space we added, after the word at auto_word.
  int auto_space, auto_word;
  // A word which isn't corrected, as it was chosen.
  int keep;
} ChatTyping;

void chat_typing_start(ChatTyping *t, char *text, size_t size, bool editing);
void chat_typing_char(ChatTyping *t, char ch, uint8_t x, uint8_t y);
void chat_typing_shift(ChatTyping *t, bool twice);
void chat_typing_symbols(ChatTyping *t);
void chat_typing_delete(ChatTyping *t);
void chat_typing_delete_word(ChatTyping *t);
void chat_typing_pick(ChatTyping *t, int index);
void chat_typing_swipe(ChatTyping *t, const char *keys, const uint8_t *xs, const uint8_t *ys,
                       int points);
// Adds a word from the phone, unless it's already there.
void chat_typing_add_word(ChatTyping *t, const char *word);
// Puts the first suggestion where the swiped word is.
void chat_typing_put_swiped(ChatTyping *t);
