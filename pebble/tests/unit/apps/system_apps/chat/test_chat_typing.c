/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#include "chat_typing.h"

#include <string.h>

#include <pbl_test.h>

// A word engine which knows a few words.
int kb_words_complete(const char *prefix, char out[][KB_WORD_MAX], int max) {
  if (max && !strcmp(prefix, "he")) {
    strcpy(out[0], "hello");
    return 1;
  }
  return 0;
}
bool kb_words_correct(const char *word, char *out, size_t size) {
  (void)size;
  bool typo = !strcmp(word, "teh") || !strcmp(word, "im");
  if (typo)
    strcpy(out, word[0] == 't' ? "the" : "i'm");
  return typo;
}
int kb_words_swipe(const char *keys, const uint8_t *xs, const uint8_t *ys, int npts,
                   char out[][KB_WORD_MAX], int max) {
  (void)keys, (void)xs, (void)ys, (void)npts, (void)max;
  strcpy(out[0], "hello");
  strcpy(out[1], "hero");
  return 2;
}
static int s_tapped;
int kb_words_taps(const char *typed, const uint8_t *xs, const uint8_t *ys, int n,
                  char out[][KB_WORD_MAX], int max) {
  (void)xs, (void)ys, (void)max;
  s_tapped = n;
  if (strcmp(typed, "wotld"))
    return 0;
  strcpy(out[0], "world");
  return 1;
}

static char s_text[32];
static ChatTyping s_typing;

static void start(const char *text, bool editing) {
  strcpy(s_text, text);
  chat_typing_start(&s_typing, s_text, sizeof(s_text), editing);
}
// Types like the keys do: letters get their case from shift.
static void type(const char *keys) {
  for (; *keys; keys++) {
    char ch = *keys;
    if (s_typing.shift && ch >= 'a' && ch <= 'z')
      ch += 'A' - 'a';
    chat_typing_char(&s_typing, ch, 1, 1);
  }
}
static void expect(const char *text) {
  pbl_test_assert_str_eq(s_text, text);
}

PBL_TEST(chat_typing, capitals) {
  start("", false);
  type("i think i am. yes  no");
  expect("I think I am. Yes. No");
  start("Hi. ", true);
  type("yes");
  expect("Hi. yes");
  start("", false);
  chat_typing_shift(&s_typing, false);
  chat_typing_shift(&s_typing, false);
  chat_typing_char(&s_typing, 'A', 1, 1);
  pbl_test_assert(!s_typing.shift);
  chat_typing_shift(&s_typing, false);
  chat_typing_shift(&s_typing, true);
  pbl_test_assert(s_typing.caps && s_typing.shift);
  chat_typing_shift(&s_typing, true);
  pbl_test_assert(!s_typing.caps && !s_typing.shift);
}

PBL_TEST(chat_typing, corrections_can_be_undone) {
  start("", false);
  type("teh ");
  expect("The ");
  pbl_test_assert_str_eq(s_typing.words[0], "Teh");
  chat_typing_delete(&s_typing);
  expect("Teh");
  // It isn't corrected again, but the next one is.
  type(" teh,");
  expect("Teh the,");
  chat_typing_pick(&s_typing, 0);
  expect("Teh teh,");
  type(" im ");
  expect("Teh teh, I'm ");
  // Nor once the word it was undone for is gone.
  start("", false);
  type("teh ");
  chat_typing_delete(&s_typing);
  chat_typing_delete_word(&s_typing);
  type("teh ");
  expect("The ");
}

PBL_TEST(chat_typing, only_capitals_give_capitals) {
  start("I'", false);
  chat_typing_add_word(&s_typing, "i'm");
  pbl_test_assert_str_eq(s_typing.words[0], "I'm");
  start("TE", false);
  chat_typing_add_word(&s_typing, "test");
  pbl_test_assert_str_eq(s_typing.words[0], "TEST");
}

PBL_TEST(chat_typing, taps_count_for_every_word) {
  start("", false);
  type("hello wotld");
  pbl_test_assert_eq(s_tapped, 5);
  type(" ");
  expect("Hello world ");
  type("ab");
  chat_typing_delete(&s_typing);
  type("cd");
  pbl_test_assert_eq(s_tapped, 3);
}

PBL_TEST(chat_typing, added_spaces) {
  start("", false);
  type("he");
  chat_typing_pick(&s_typing, 0);
  expect("Hello ");
  type(". ");
  expect("Hello. ");
  type("so ");
  type(",");
  expect("Hello. So ,");
}

PBL_TEST(chat_typing, swipes) {
  start("Oh", false);
  chat_typing_swipe(&s_typing, "helo", NULL, NULL, 0);
  expect("Oh hello ");
  // The phone knows better.
  s_typing.suggestions = 0;
  chat_typing_add_word(&s_typing, "help");
  chat_typing_add_word(&s_typing, "Help");
  chat_typing_put_swiped(&s_typing);
  pbl_test_assert_eq(s_typing.suggestions, 1);
  expect("Oh help ");
  chat_typing_delete(&s_typing);
  expect("Oh ");
  chat_typing_swipe(&s_typing, "hero", NULL, NULL, 0);
  chat_typing_pick(&s_typing, 1);
  expect("Oh hero ");
  chat_typing_delete_word(&s_typing);
  expect("Oh ");
}

PBL_TEST(chat_typing, stays_in_the_draft) {
  start("0123456789012345678901234567 ", false);
  type("teh   ");
  chat_typing_swipe(&s_typing, "helo", NULL, NULL, 0);
  chat_typing_pick(&s_typing, 0);
  pbl_test_assert(strlen(s_text) < sizeof(s_text));
}

PBL_TEST(chat_typing, deletes_whole_characters) {
  start("a👍", false);
  chat_typing_delete(&s_typing);
  expect("a");
}
