/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "clar.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/vcard/vcard.h>

// Enough of the end of a number to tell the ones of the cases apart
#define KEY_DIGITS 9U

#define E5  "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
#define E20 E5 E5 E5 E5

static struct pbl_vcard_parser s_parser;
static char s_got[4096];
static char s_big[20000];
static uint8_t *s_room;

static void prv_append(const char *text) {
  snprintf(s_got + strlen(s_got), sizeof(s_got) - strlen(s_got), "%s", text);
}

// Every number of a card that has a name, as it is dialled, by its end and once only, with the
// name
static void prv_keyed(const struct pbl_vcard *card, void *arg) {
  char keys[PBL_VCARD_NUMBERS_MAX][KEY_DIGITS + 1U];

  cl_assert_equal_p(arg, s_got);
  cl_assert(strlen(card->name) <= PBL_VCARD_NAME_MAX);
  cl_assert(card->num_numbers <= PBL_VCARD_NUMBERS_MAX);
  if (card->name[0] == '\0') {
    return;
  }

  for (size_t i = 0U; i < card->num_numbers; i++) {
    bool twice = false;

    cl_assert(strlen(card->numbers[i]) <= PBL_VCARD_NUMBER_MAX);
    cl_assert(pbl_vcard_number_dialled(card->numbers[i], keys[i], KEY_DIGITS) > 0U);
    for (size_t j = 0U; j < i; j++) {
      twice = twice || strcmp(keys[i], keys[j]) == 0;
    }
    if (!twice) {
      prv_append(keys[i]);
      prv_append("=");
      prv_append(card->name);
      prv_append("|");
    }
  }
}

// Every card as it is handed: name, then numbers
static void prv_raw(const struct pbl_vcard *card, void *arg) {
  cl_assert_equal_p(arg, s_got);
  prv_append("[");
  prv_append(card->name);
  for (size_t i = 0U; i < card->num_numbers; i++) {
    prv_append("|");
    prv_append(card->numbers[i]);
  }
  prv_append("]");
}

// A piece as a copy that ends where its allocation does, for a read past its end to be caught
static void prv_feed(const char *data, size_t len) {
  uint8_t *copy = s_room + sizeof(s_big) - len;

  cl_assert(len <= sizeof(s_big));
  memcpy(copy, data, len);
  pbl_vcard_parser_feed(&s_parser, copy, len);
}

// Whole, cut in two at every byte, a byte at a time, and in pieces of 7
static void prv_case(const char *cards, size_t len, const char *expect) {
  for (size_t cut = 0U; cut <= len + 2U; cut++) {
    s_got[0] = '\0';
    pbl_vcard_parser_init(&s_parser, prv_keyed, s_got);
    if (cut <= len) {
      prv_feed(cards, cut);
      prv_feed(cards + cut, len - cut);
    } else {
      const size_t piece = cut == len + 1U ? 1U : 7U;

      for (size_t i = 0U; i < len; i += piece) {
        prv_feed(cards + i, len - i < piece ? len - i : piece);
      }
    }
    pbl_vcard_parser_finish(&s_parser);

    cl_assert_equal_s(s_got, expect);
  }
}

#define CASE(cards, expect) prv_case(cards, sizeof(cards) - 1U, expect)

static void prv_parse(pbl_vcard_fn *fn, const char *cards) {
  s_got[0] = '\0';
  pbl_vcard_parser_init(&s_parser, fn, s_got);
  pbl_vcard_parser_feed(&s_parser, (const uint8_t *)cards, strlen(cards));
  pbl_vcard_parser_finish(&s_parser);
}

static size_t prv_print(size_t n, const char *text) {
  return n + (size_t)snprintf(s_big + n, sizeof(s_big) - n, "%s", text);
}

void test_vcard__initialize(void) {
  s_room = malloc(sizeof(s_big));
  cl_assert(s_room != nullptr);
}

void test_vcard__cleanup(void) {
  free(s_room);
}

void test_vcard__v30_crlf(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Doe;John;;;\r\nFN:John Doe\r\nTEL;TYPE=CELL:+34 600 111 222\r\nEND:VCARD\r\n",
      "600111222=John Doe|");
}

void test_vcard__v30_lf_no_end_of_line_at_the_end(void) {
  CASE("BEGIN:VCARD\nVERSION:3.0\nFN:Ann\nTEL:600111222\nEND:VCARD", "600111222=Ann|");
}

void test_vcard__v21(void) {
  CASE("BEGIN:VCARD\r\nVERSION:2.1\r\nN:Doe;John\r\nTEL;CELL:600-111-222\r\nEND:VCARD\r\n",
       "600111222=John Doe|");
}

void test_vcard__two_cards_blank_lines_between(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:A\r\nTEL:111\r\nEND:VCARD\r\n\r\n\r\nBEGIN:VCARD\r\nVERSION:3.0\r\nFN:B\r\nTEL:222\r\nEND:VCARD\r\n",
      "111=A|222=B|");
}

void test_vcard__folded_lines_v30_the_space_goes(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:John Jac\r\n ob Doe\r\nTEL;TYPE=CE\r\n\tLL:600\r\n 111222\r\nEND:VCARD\r\n",
      "600111222=John Jacob Doe|");
}

void test_vcard__folded_lines_v21_the_space_stays(void) {
  CASE("BEGIN:VCARD\r\nVERSION:2.1\r\nFN:John\r\n Jacob\r\n Doe\r\nTEL:600111222\r\nEND:VCARD\r\n",
       "600111222=John Jacob Doe|");
}

void test_vcard__groups_and_parameters_any_case(void) {
  CASE(
      "begin:vcard\r\nversion:3.0\r\nitem1.fn:Ann Lee\r\nitem1.TEL;TYPE=CELL:600111222\r\nitem2.Tel;type=\"a:b\";PREF:+34 911 222 333\r\nEnd:VCard\r\n",
      "600111222=Ann Lee|911222333=Ann Lee|");
}

void test_vcard__several_numbers_one_twice_one_empty(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ann\r\nTEL:600111222\r\nTEL:+34600111222\r\nTEL:\r\nTEL;WORK:911222333\r\nTEL:112\r\nEND:VCARD\r\n",
      "600111222=Ann|911222333=Ann|112=Ann|");
}

void test_vcard__more_numbers_than_are_kept_of_a_card(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:Ann\r\nTEL:1\r\nTEL:2\r\nTEL:3\r\nTEL:4\r\nTEL:5\r\nTEL:6\r\nTEL:7\r\nTEL:8\r\nTEL:9\r\nTEL:10\r\nEND:VCARD\r\n",
      "1=Ann|2=Ann|3=Ann|4=Ann|5=Ann|6=Ann|7=Ann|8=Ann|");
}

void test_vcard__no_fn_the_name_in_parts_given_name_first(void) {
  CASE("BEGIN:VCARD\r\nVERSION:3.0\r\nN:Doe;John;Q;Dr;Jr\r\nTEL:111\r\nEND:VCARD\r\n",
       "111=John Doe|");
}

void test_vcard__no_fn_family_name_only_given_name_only(void) {
  CASE(
      "BEGIN:VCARD\r\nN:Doe\r\nTEL:111\r\nEND:VCARD\r\nBEGIN:VCARD\r\nN:;John;;;\r\nTEL:222\r\nEND:VCARD\r\n",
      "111=Doe|222=John|");
}

void test_vcard__fn_wins_wherever_it_is_an_empty_fn_does_not(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:Shown\r\nN:Doe;John\r\nTEL:111\r\nEND:VCARD\r\nBEGIN:VCARD\r\nN:Doe;John\r\nFN:Shown\r\nTEL:222\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nFN:\r\nN:Doe;John\r\nTEL:333\r\nEND:VCARD\r\n",
      "111=Shown|222=Shown|333=John Doe|");
}

void test_vcard__no_name_at_all_no_number_at_all(void) {
  CASE(
      "BEGIN:VCARD\r\nN:;;;;\r\nTEL:111\r\nEND:VCARD\r\nBEGIN:VCARD\r\nFN:Ann\r\nEND:VCARD\r\nBEGIN:VCARD\r\nFN:Bob\r\nTEL:abc\r\nEND:VCARD\r\n",
      "");
}

void test_vcard__escapes_in_fn_and_in_n(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:Doe\\, John\\; Jr \\\\ a\\nb\\\r\nTEL:111\r\nEND:VCARD\r\nBEGIN:VCARD\r\nN:Doe\\;Roe;Jo\\,hn;;;\r\nTEL:222\r\nEND:VCARD\r\n",
      "111=Doe, John; Jr \\ a b|222=Jo,hn Doe;Roe|");
}

void test_vcard__quoted_printable_names_v21_with_a_soft_line_break(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:2.1\r\nN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:Garc=C3=ADa;Jos=C3=A9;;;\r\n"
      "FN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:Jos=C3=A9 Garc=\r\n=C3=ADa=3B x\r\nTEL;CELL:600111222\r\nEND:VCARD\r\n",
      "600111222=Jos\xc3\xa9 Garc\xc3\xad"
      "a; x|");
}

void test_vcard__quoted_printable_n_only_coded_separator_bad_codes(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:2.1\r\nN;encoding=quoted-printable:A=3BB=ZZ=4;C=G1\r\nTEL:111\r\nEND:VCARD\r\n",
      "111=C=G1 A;B=ZZ=4|");
}

void test_vcard__equals_sign_at_the_end_of_a_plain_line_does_not_join_the_next(void) {
  CASE("BEGIN:VCARD\r\nFN:a=\r\nTEL:111\r\nEND:VCARD\r\n", "111=a=|");
}

void test_vcard__name_of_39_bytes_then_a_2_byte_character_cut_before_it(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:123456789012345678901234567890123456789\xc3\xa9zz\r\nTEL:111\r\nEND:VCARD\r\n",
      "111=123456789012345678901234567890123456789|");
}

void test_vcard__name_of_40_2_byte_characters_20_kept(void) {
  CASE("BEGIN:VCARD\r\nFN:" E20 E20 "\r\nTEL:111\r\nEND:VCARD\r\n", "111=" E20 "|");
}

void test_vcard__name_of_38_bytes_then_a_4_byte_character_cut_before_it_spaces_around_go(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:   12345678901234567890123456789012345678\xf0\x9f\x98\x80 \r\nTEL:111\r\nEND:VCARD\r\n",
      "111=12345678901234567890123456789012345678|");
}

void test_vcard__garbage(void) {
  CASE(
      "hello\r\n\r\n:::\r\n;;;;\r\n.\r\nTEL:123\r\nFN:Nobody\r\n\xff\xfe\x00\x01:\x02\r\nEND:VCARD\r\nBEGIN:NOTE\r\nFN:x\r\n"
      "TEL:5\r\nEND:NOTE\r\n \r\n\t\r\n=\r\nBEGIN:VCARD\r\nFN:Lost\r\nTEL:777\r\n",
      "");
}

void test_vcard__card_inside_a_card_is_skipped_and_the_card_goes_on(void) {
  CASE(
      "BEGIN:VCARD\r\nVERSION:2.1\r\nFN:Ann\r\nTEL:111\r\nAGENT:\r\nBEGIN:VCARD\r\nFN:Agent\r\n"
      "TEL:999\r\nBEGIN:VCARD\r\nTEL:998\r\nEND:VCARD\r\nTEL:997\r\nEND:VCARD\r\nTEL:222\r\n"
      "END:VCARD\r\nTEL:9\r\nBEGIN:VCARD\r\nFN:Bob\r\nTEL:333\r\nEND:VCARD\r\n",
      "111=Ann|222=Ann|333=Bob|");
}

void test_vcard__card_inside_a_card_that_never_ends_takes_the_card_with_it(void) {
  CASE("BEGIN:VCARD\r\nFN:Lost\r\nTEL:777\r\nBEGIN:VCARD\r\nFN:Ann\r\nTEL:111\r\nEND:VCARD\r\n",
       "");
}

void test_vcard__what_is_not_utf8_becomes_question_marks(void) {
  // Latin-1, a longer form of a slash, half a surrogate pair, a character cut short, a good one
  CASE(
      "BEGIN:VCARD\r\nFN:Jos\xe9 Garc\xed"
      "a\r\nTEL:111\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nFN:a\xc0\xaf"
      "b\xed\xa0\x80"
      "c\xe2\x82\r\nTEL:222\r\nEND:VCARD\r\n"
      "BEGIN:VCARD\r\nVERSION:2.1\r\nFN;ENCODING=QUOTED-PRINTABLE:=E9=C3=A9=F4=90=80=80\r\nTEL:333\r\n"
      "END:VCARD\r\n",
      "111=Jos? Garc?a|222=a??b???c??|333=?\xc3\xa9????|");
}

void test_vcard__control_characters_in_a_name_become_spaces_lone_cr_ignored(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:A\tB\x01"
      "C\rD\r\nTEL:111\r\nEND:VCARD\r\n",
      "111=A B CD|");
}

void test_vcard__number_with_pause_extension_letters(void) {
  CASE(
      "BEGIN:VCARD\r\nFN:Ann\r\nTEL:600111222,,123#\r\nTEL:tel:+34-911-222-333;ext=55\r\nTEL:(555) 000 1111 x22\r\nTEL:w123\r\nEND:VCARD\r\n",
      "600111222=Ann|911222333=Ann|550001111=Ann|123=Ann|");
}

void test_vcard__over_long_folded_line_between_good_ones(void) {
  size_t n;

  // A picture: a line far longer than is looked at, folded
  n = prv_print(0U, "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ann\r\nPHOTO;ENCODING=b;TYPE=JPEG:");
  for (size_t i = 0U; i < 9000U; i++) {
    if (i % 70U == 69U) {
      n = prv_print(n, "\r\n ");
    }
    s_big[n++] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ:;=\\"[i % 30U];
  }
  n = prv_print(n, "=\r\nTEL:600111222\r\nEND:VCARD\r\n");

  prv_case(s_big, n, "600111222=Ann|");
}

void test_vcard__over_long_name_and_a_number_past_the_length_looked_at(void) {
  size_t n;

  n = prv_print(0U, "BEGIN:VCARD\r\nFN:");
  memset(s_big + n, 'x', 1000U);
  n = prv_print(n + 1000U, "\r\nTEL;TYPE=");
  memset(s_big + n, 'y', 600U);
  n = prv_print(n + 600U, ":999\r\nTEL:111\r\nEND:VCARD\r\n");

  prv_case(s_big, n, "111=xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx|");
}

void test_vcard__over_long_quoted_printable_name_over_many_soft_breaks(void) {
  size_t n;

  n = prv_print(0U, "BEGIN:VCARD\r\nVERSION:2.1\r\nFN;ENCODING=QUOTED-PRINTABLE:");
  for (size_t i = 0U; i < 200U; i++) {
    n = prv_print(n, i % 20U == 19U ? "=C3=A9=\r\n" : "=C3=A9");
  }
  n = prv_print(n, "\r\nTEL:111\r\nEND:VCARD\r\n");

  prv_case(s_big, n, "111=" E20 "|");
}

void test_vcard__what_follows_a_cut_quoted_printable_line_is_not_a_line_of_its_own(void) {
  size_t n;

  n = prv_print(0U, "BEGIN:VCARD\r\nVERSION:2.1\r\nFN;ENCODING=QUOTED-PRINTABLE:");
  memset(s_big + n, 'a', 300U);
  n = prv_print(
      n + 300U,
      "=\r\nTEL:999=\r\nEND:VCARD=\r\nBEGIN:VCARD=\r\nFN:Eve\r\nTEL:111\r\nEND:VCARD\r\n");

  prv_case(s_big, n, "111=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa|");
}

void test_vcard__quoted_printable_line_cut_inside_a_code(void) {
  size_t n;

  // 29 bytes before the value, which is then cut after the first byte of a code
  n = prv_print(0U, "BEGIN:VCARD\r\nVERSION:2.1\r\nFN;ENCODING=QUOTED-PRINTABLE:");
  memset(s_big + n, ' ', 191U);
  n = prv_print(n + 191U,
                "abcdefghijklmnopqrstuvwxyz0123456=C3=A9=C3=A9\r\nTEL:111\r\nEND:VCARD\r\n");

  prv_case(s_big, n, "111=abcdefghijklmnopqrstuvwxyz0123456|");
}

void test_vcard__cards_are_handed_as_written(void) {
  prv_parse(prv_raw,
            "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:  Ann Lee \r\nTEL;TYPE=CELL: +34 600 111 222 \r\n"
            "TEL:600111222\r\nTEL:(555) 000-1111 x22\r\nEND:VCARD\r\n");
  cl_assert_equal_s(s_got, "[Ann Lee|+34 600 111 222|600111222|(555) 000-1111 x22]");
}

void test_vcard__cards_without_a_name_or_a_number_are_handed_too(void) {
  prv_parse(prv_raw,
            "BEGIN:VCARD\r\nTEL:111\r\nEND:VCARD\r\nBEGIN:VCARD\r\nFN:Ann\r\nTEL:none\r\nTEL:\r\n"
            "END:VCARD\r\nBEGIN:VCARD\r\nEND:VCARD\r\n");
  cl_assert_equal_s(s_got, "[|111][Ann][]");
}

void test_vcard__numbers_are_bounded(void) {
  // Ten numbers, the second of 50 bytes
  prv_parse(
      prv_raw,
      "BEGIN:VCARD\r\nFN:Ann\r\nTEL:1\r\nTEL:12345678901234567890123456789012345678901234567890"
      "\r\nTEL:3\r\nTEL:4\r\nTEL:5\r\nTEL:6\r\nTEL:7\r\nTEL:8\r\nTEL:9\r\nTEL:10\r\n"
      "END:VCARD\r\n");
  cl_assert_equal_s(s_got, "[Ann|1|1234567890123456789012345678901234567890|3|4|5|6|7|8]");
}

void test_vcard__a_card_that_does_not_end_is_dropped(void) {
  pbl_vcard_parser_init(&s_parser, prv_raw, s_got);
  s_got[0] = '\0';
  prv_feed("BEGIN:VCARD\r\nVERSION:2.1\r\nFN:Lost\r\nTEL:777\r\n", 44U);
  pbl_vcard_parser_finish(&s_parser);
  cl_assert_equal_s(s_got, "");

  // The parser then takes another stream, with nothing left of the first
  prv_feed("END:VCARD\r\nBEGIN:VCARD\r\nFN:Ann\r\n Lee\r\nTEL:111\r\nEND:VCARD", 56U);
  pbl_vcard_parser_finish(&s_parser);
  cl_assert_equal_s(s_got, "[AnnLee|111]");
}

static void prv_parts(const char *parts, const char *expect) {
  char name[PBL_VCARD_NAME_MAX + 1U];
  char text[128];

  memset(name, 'x', sizeof(name));
  snprintf(text, sizeof(text), "%s", parts);
  cl_assert_equal_i(pbl_vcard_name_from_parts(text, name), strlen(expect));
  cl_assert_equal_s(name, expect);
}

void test_vcard__name_from_parts(void) {
  prv_parts("Doe;John;Q;Dr;Jr", "John Doe");
  prv_parts("Doe;John", "John Doe");
  prv_parts(" Doe ; John ", "John Doe");
  prv_parts("Doe", "Doe");
  prv_parts(";John", "John");
  prv_parts("", "");
  prv_parts(";;;;", "");
  prv_parts("Doe\\;Roe;John", "John Doe;Roe");
  prv_parts(
      "Garc\xed"
      "a;Jos\xc3\xa9",
      "Jos\xc3\xa9 Garc?a");
  // Cut to what a name takes: the family name where it has no room, or none of it
  prv_parts("Abcdefghijklmnopqrstuvwxyz;Abcdefghijklmnopqrstuvwxyz",
            "Abcdefghijklmnopqrstuvwxyz Abcdefghijklm");
  prv_parts("Doe;123456789012345678901234567890123456789",
            "123456789012345678901234567890123456789");
  prv_parts("Doe;1234567890123456789012345678901234567890123",
            "1234567890123456789012345678901234567890");
}

static void prv_dialled(const char *number, size_t max, const char *expect) {
  char dialled[32];

  memset(dialled, 'x', sizeof(dialled));
  cl_assert_equal_i(pbl_vcard_number_dialled(number, dialled, max), strlen(expect));
  cl_assert_equal_s(dialled, expect);
}

void test_vcard__number_as_dialled(void) {
  prv_dialled("+34 600 111 222", 20U, "+34600111222");
  prv_dialled("0034600111222", 20U, "0034600111222");
  prv_dialled("(600) 111-222", 20U, "600111222");
  prv_dialled("+1 (212) 555-1234", 20U, "+12125551234");
  prv_dialled("5+5", 20U, "55");
  prv_dialled("112", 20U, "112");
  prv_dialled("*100#", 20U, "*100#");
  prv_dialled("", 20U, "");
  prv_dialled("+", 20U, "");
  prv_dialled("*#", 20U, "");
  prv_dialled("unknown", 20U, "");

  // What is dialled once the call is answered is left out
  prv_dialled("600111222p99", 20U, "600111222");
  prv_dialled("600111222P99", 20U, "600111222");
  prv_dialled("600111222W99", 20U, "600111222");
  prv_dialled("600111222w99", 20U, "600111222");
  prv_dialled("600111222,,123#", 20U, "600111222");
  prv_dialled("w123;456", 20U, "123");

  // The end of a number that does not fit
  prv_dialled("12345678901234567890", 9U, "234567890");
  prv_dialled("+34 600 111 222", 1U, "2");
  prv_dialled("+34 600 111 222", 0U, "");
}

static void prv_same(const char *a, const char *b, bool same) {
  cl_assert_equal_i(pbl_vcard_number_same(a, b), same);
  cl_assert_equal_i(pbl_vcard_number_same(b, a), same);
}

void test_vcard__numbers_that_are_the_same(void) {
  prv_same("600111222", "600111222", true);
  prv_same("112", "112", true);
  prv_same("*100#", "*100#", true);
  prv_same("", "", false);

  // With and without the code of a country, and the zero of a national number
  prv_same("+34600111222", "600111222", true);
  prv_same("0034600111222", "600111222", true);
  prv_same("0034600111222", "+34600111222", true);
  prv_same("+31612345678", "0612345678", true);
  prv_same("+442079460958", "02079460958", true);
  prv_same("+4402079460958", "02079460958", true);
  prv_same("+3516001112222", "6001112222", true);
  prv_same("+35106001112222", "6001112222", true);
  prv_same("+12125551234", "2125551234", true);
  prv_same("12125551234", "2125551234", true);
  prv_same("0612345678", "612345678", true);

  // Numbers that only differ above their last digits
  prv_same("2125551234", "3125551234", false);
  prv_same("12125551234", "13125551234", false);
  prv_same("+12125551234", "+442125551234", false);
  prv_same("+34600111222", "+35600111222", false);

  // More in front than tells where a number is dialled from
  prv_same("2125551234", "5551234", false);
  prv_same("342125551234", "2125551234", false);
  prv_same("+123452125551234", "2125551234", false);
  prv_same("+12342125551234", "2125551234", false);
  prv_same("+0342125551234", "2125551234", false);
  prv_same("+34600111222", "+600111222", false);

  // Too few digits in common
  prv_same("+34600111", "600111", false);
  prv_same("0100", "100", false);

  // The codes of a network
  prv_same("*100#", "100", false);
  prv_same("*100#", "*100", false);
  prv_same("+34*6001112", "*6001112", false);
}

static void prv_count(const struct pbl_vcard *card, void *arg) {
  size_t *cards = arg;

  cl_assert(strlen(card->name) <= PBL_VCARD_NAME_MAX);
  cl_assert(card->num_numbers <= PBL_VCARD_NUMBERS_MAX);
  for (size_t i = 0U; i < card->num_numbers; i++) {
    cl_assert(strlen(card->numbers[i]) <= PBL_VCARD_NUMBER_MAX);
  }
  (*cards)++;
}

void test_vcard__random_pieces_of_cards_and_noise(void) {
  static const char *const bits[] = {
    "BEGIN:VCARD\r\n",
    "END:VCARD\r\n",
    "FN",
    "N",
    "TEL",
    ":",
    ";",
    "\r\n",
    "\n",
    " ",
    "\t",
    "=",
    "=C3",
    "\\",
    "ENCODING=QUOTED-PRINTABLE",
    "VERSION:2.1\r\n",
    "item1.",
    "\"",
    "600111222",
    "Name",
    "\xc3\xa9",
    "\xff",
    ".",
    "=\r\n",
  };
  uint32_t seed = 1U;
  size_t cards = 0U;

  // Nothing may go out of bounds, which the callback and the copies of the pieces check
  for (unsigned int run = 0U; run < 2000U; run++) {
    pbl_vcard_parser_init(&s_parser, prv_count, &cards);
    for (unsigned int piece = 0U; piece < 40U; piece++) {
      char text[128];
      size_t len = 0U;
      size_t cut;

      for (unsigned int i = 0U; i < 3U; i++) {
        seed = seed * 1664525U + 1013904223U;
        len += (size_t)snprintf(text + len, sizeof(text) - len, "%s",
                                bits[(seed >> 10) % (sizeof(bits) / sizeof(bits[0]))]);
      }
      seed = seed * 1664525U + 1013904223U;
      cut = (seed >> 10) % (len + 1U);

      prv_feed(text, cut);
      prv_feed(text + cut, len - cut);
    }
    pbl_vcard_parser_finish(&s_parser);
  }

  // Some of it makes cards
  cl_assert(cards > 100U);
}
