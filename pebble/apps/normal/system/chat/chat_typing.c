/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#include "chat_typing.h"

#ifdef CONFIG_TOUCH

#include <ctype.h>
#include <string.h>

static bool prv_alpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool prv_append(ChatTyping *t, char ch) {
  size_t len = strlen(t->text);
  if (len + 1 >= t->size)
    return false;
  t->text[len] = ch;
  t->text[len + 1] = 0;
  return true;
}

// Where the word at the end starts, or -1 if there's none, or it's part of something else.
static int prv_last_word(const char *text) {
  int end = strlen(text), start = end;
  while (start && (prv_alpha(text[start - 1]) || text[start - 1] == '\''))
    --start;
  while (text[start] == '\'')
    ++start;
  if (start == end || end - start >= KB_WORD_MAX)
    return -1;
  uint8_t before = start ? text[start - 1] : ' ';
  return before >= 0x80 || isdigit(before) ? -1 : start;
}

// teh -> the, Teh -> The, TEH -> THE, i'm -> I'm
static void prv_match_case(const char *style, char *word) {
  int upper = 0;
  bool lower = false;
  for (const char *c = style; *c; c++) {
    upper += !!isupper((uint8_t)*c);
    lower = lower || islower((uint8_t)*c);
  }
  bool all = upper > 1 && !lower;
  for (char *c = word; *c; c++) {
    if (all || (c == word && isupper((uint8_t)style[0])))
      *c = toupper((uint8_t)*c);
  }
  if (word[0] == 'i' && (!word[1] || word[1] == '\''))
    word[0] = 'I';
}

static void prv_auto_shift(ChatTyping *t) {
  if (t->symbols || t->caps || t->editing)
    return;
  int len = strlen(t->text), end = len;
  while (end && t->text[end - 1] == ' ')
    --end;
  t->shift = !end || (end < len && strchr(".!?", t->text[end - 1]));
}

// Lowercases the word at start into prefix, and corrects it. False if it should stay.
static bool prv_correct(ChatTyping *t, int start, char *prefix, char *out) {
  int len = strlen(t->text + start);
  for (int i = 0; i <= len; i++)
    prefix[i] = tolower((uint8_t)t->text[start + i]);
  if (t->taps != len)
    t->taps = 0;
  char found[1][KB_WORD_MAX];
  if (t->taps && kb_words_taps(prefix, t->tap_x, t->tap_y, t->taps, found, 1)) {
    strcpy(out, found[0]);
    return true;
  }
  return len > 1 && kb_words_correct(prefix, out, KB_WORD_MAX);
}

// The text changed.
static void prv_edited(ChatTyping *t) {
  t->undo = t->swiped = false;
  t->auto_space = 0;
  t->suggestions = t->corrections = 0;
  t->prefix[0] = 0;
  prv_auto_shift(t);
}

static void prv_suggest(ChatTyping *t) {
  prv_edited(t);
  if (t->keep >= (int)strlen(t->text))
    t->keep = -1;
  int start = prv_last_word(t->text);
  if (start < 0) {
    t->taps = 0;
    return;
  }
  t->word_start = start;
  strcpy(t->style, t->text + start);
  if (start != t->keep && prv_correct(t, start, t->prefix, t->words[0]))
    t->suggestions = t->corrections = 1;
  else
    for (int i = 0; i <= (int)strlen(t->style); i++)
      t->prefix[i] = tolower((uint8_t)t->style[i]);
  t->suggestions += kb_words_complete(t->prefix, t->words + t->suggestions, 3 - t->suggestions);
  for (int i = 0; i < t->suggestions; i++)
    prv_match_case(t->style, t->words[i]);
}

void chat_typing_start(ChatTyping *t, char *text, size_t size, bool editing) {
  *t = (ChatTyping){.text = text, .size = size, .editing = editing, .keep = -1};
  prv_suggest(t);
}

static bool prv_autocorrect(ChatTyping *t) {
  int start = prv_last_word(t->text);
  if (start < 0 || start == t->keep)
    return false;
  char typed[KB_WORD_MAX], lower[KB_WORD_MAX], fixed[KB_WORD_MAX];
  strcpy(typed, t->text + start);
  if (!prv_correct(t, start, lower, fixed))
    strcpy(fixed, typed);
  prv_match_case(typed, fixed);
  if (!strcmp(fixed, typed) || start + strlen(fixed) + 2 > t->size)
    return false;
  strcpy(t->text + start, fixed);
  strcpy(t->words[0], typed);
  t->word_start = start;
  t->undo_len = strlen(fixed);
  return true;
}

void chat_typing_char(ChatTyping *t, char ch, uint8_t x, uint8_t y) {
  int len = strlen(t->text);
  bool ends_word = strchr(" .,!?;:)", ch);
  if (ch == ' ' && len > 1 && t->text[len - 1] == ' ' &&
      (isalnum((uint8_t)t->text[len - 2]) || strchr("\"')]}", t->text[len - 2]))) {
    if (prv_append(t, ' '))
      t->text[len - 1] = '.';
    prv_suggest(t);
    return;
  }
  if (len && t->auto_space == len && strchr(".,!?;:)'\"", ch)) {
    t->text[len - 1] = 0;
    t->keep = t->auto_word;
  }
  bool corrected = ends_word && prv_autocorrect(t);
  if (ends_word)
    t->keep = -1;
  bool added = prv_append(t, ch);
  if (added && !t->symbols && prv_alpha(ch) && t->taps < KB_WORD_MAX) {
    // It was reset if there was no word before this.
    t->tap_x[t->taps] = x;
    t->tap_y[t->taps++] = y;
  }
  if (!t->symbols)
    t->shift = t->caps;
  if (!corrected) {
    prv_suggest(t);
    return;
  }
  prv_edited(t);
  t->taps = 0;
  t->undo = true;
  t->suggestions = 1;
}

void chat_typing_shift(ChatTyping *t, bool twice) {
  t->caps = twice && t->shift && !t->symbols && !t->caps;
  t->shift = t->caps || !t->shift;
}

void chat_typing_symbols(ChatTyping *t) {
  t->symbols = !t->symbols;
  t->shift = t->caps = false;
  prv_auto_shift(t);
}

void chat_typing_delete(ChatTyping *t) {
  if (t->undo)
    chat_typing_pick(t, 0);
  int len = strlen(t->text);
  if (!len)
    return;
  if (t->swiped) {
    len = t->word_start;
  } else {
    if (t->taps && prv_alpha(t->text[len - 1]))
      --t->taps;
    do {
      --len;
    } while (len && ((uint8_t)t->text[len] & 0xc0) == 0x80);
  }
  t->text[len] = 0;
  prv_suggest(t);
}

void chat_typing_delete_word(ChatTyping *t) {
  int len = strlen(t->text);
  while (len && t->text[len - 1] == ' ')
    --len;
  while (len && t->text[len - 1] != ' ')
    --len;
  t->text[len] = 0;
  prv_suggest(t);
}

void chat_typing_pick(ChatTyping *t, int index) {
  if (index >= t->suggestions)
    return;
  const char *word = t->words[index];
  int start = t->word_start, len = strlen(word);
  if (t->undo) {
    const char *after = t->text + start + t->undo_len;
    if (start + len + strlen(after) + 1 > t->size)
      return;
    memmove(t->text + start + len, after, strlen(after) + 1);
    memcpy(t->text + start, word, len);
    t->keep = start;
    prv_suggest(t);
    return;
  }
  if (start + len + 2 > (int)t->size)
    return;
  strcpy(t->text + start, word);
  strcat(t->text, " ");
  if (!t->symbols)
    t->shift = t->caps;
  prv_suggest(t);
  t->auto_space = strlen(t->text);
  t->auto_word = start;
}

void chat_typing_put_swiped(ChatTyping *t) {
  int len = t->swipe_start;
  bool space = len && !strchr(" \n(", t->text[len - 1]);
  if (!t->suggestions || len + space + strlen(t->words[0]) + 2 > t->size) {
    t->suggestions = 0;
    return;
  }
  t->text[len] = 0;
  if (space)
    prv_append(t, ' ');
  int start = len + space, suggestions = t->suggestions;
  strcpy(t->text + start, t->words[0]);
  strcat(t->text, " ");
  if (!t->symbols)
    t->shift = t->caps;
  t->taps = 0;
  prv_edited(t);
  t->suggestions = suggestions;
  t->swiped = true;
  t->word_start = t->auto_word = start;
  t->auto_space = strlen(t->text);
}

void chat_typing_swipe(ChatTyping *t, const char *keys, const uint8_t *xs, const uint8_t *ys,
                       int points) {
  strcpy(t->style, t->caps ? "AA" : t->shift ? "A" : "a");
  t->swipe_start = strlen(t->text);
  prv_edited(t);
  t->suggestions = kb_words_swipe(keys, xs, ys, points, t->words, 3);
  for (int i = 0; i < t->suggestions; i++)
    prv_match_case(t->style, t->words[i]);
  chat_typing_put_swiped(t);
}

void chat_typing_add_word(ChatTyping *t, const char *word) {
  if (t->suggestions == 3 || strlen(word) >= KB_WORD_MAX)
    return;
  for (int i = 0; i < t->suggestions; i++) {
    if (!strcasecmp(t->words[i], word))
      return;
  }
  strcpy(t->words[t->suggestions], word);
  prv_match_case(t->style, t->words[t->suggestions++]);
}
#endif
