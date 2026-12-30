/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup vcard vCard
 * @ingroup lib
 * @brief Names and phone numbers out of a stream of vCards.
 *
 * The parser takes the cards of a phone book as they come, in pieces cut anywhere, and hands
 * each card as it ends: its name and its phone numbers, the rest of it is skipped. Cards of
 * versions 2.1 and 3.0 are understood. Nothing is allocated, and no line, name or number takes
 * more than its bound whatever comes in. What is handed is UTF-8: a byte that is not part of a
 * character of UTF-8 is replaced by a question mark, so a name in another coding loses its
 * letters beyond ASCII.
 *
 * @code{.c}
 * static void prv_card(const struct pbl_vcard *card, void *arg) {
 *   for (size_t i = 0U; i < card->num_numbers; i++) {
 *     printf("%s: %s\n", card->name, card->numbers[i]);
 *   }
 * }
 *
 * static struct pbl_vcard_parser s_parser;
 *
 * pbl_vcard_parser_init(&s_parser, prv_card, NULL);
 * pbl_vcard_parser_feed(&s_parser, data, len);
 * pbl_vcard_parser_finish(&s_parser);
 * @endcode
 * @{
 */

/** @brief Longest name kept, in bytes of UTF-8: a longer one is cut between two characters. */
#define PBL_VCARD_NAME_MAX 40U
/** @brief Longest number kept, in bytes: a longer one is cut. */
#define PBL_VCARD_NUMBER_MAX 40U
/** @brief Most numbers kept of one card: the ones after are dropped. */
#define PBL_VCARD_NUMBERS_MAX 8U
/** @brief Fewest digits two numbers written in different ways have in common to be the same. */
#define PBL_VCARD_NUMBER_SAME_MIN 7U
/** @brief Longest line looked at, once unfolded: the rest of a longer one is dropped. */
#define PBL_VCARD_LINE_MAX 256U

/** @brief What is kept of a card. */
struct pbl_vcard {
  /**
   * Name: the formatted one, FN, or else the given and family names of N. Empty if the card has
   * none. Without the spaces around it, and with spaces in place of control characters. A card
   * inside the card, as of an agent, is skipped whole.
   */
  char name[PBL_VCARD_NAME_MAX + 1U];
  /** Numbers, TEL, as written but for the spaces around them, in the order of the card. */
  char numbers[PBL_VCARD_NUMBERS_MAX][PBL_VCARD_NUMBER_MAX + 1U];
  /** How many numbers there are. One without a digit does not count. */
  size_t num_numbers;
};

/**
 * @brief Takes a card that ended.
 *
 * @param card Card, valid during the call only.
 * @param arg Argument given to @ref pbl_vcard_parser_init.
 */
typedef void pbl_vcard_fn(const struct pbl_vcard *card, void *arg);

/** @brief Parser of one stream of cards. */
struct pbl_vcard_parser {
  /** @cond INTERNAL_HIDDEN */
  pbl_vcard_fn *fn;
  void *arg;
  // The line in course, unfolded, without its end
  char line[PBL_VCARD_LINE_MAX];
  size_t len;
  bool truncated;
  // The last character of the line as it came, before it was unfolded
  char last;
  // The line ended, unless the next one turns out to continue it
  bool ended;
  bool in_card;
  // Cards open inside the card
  uint8_t nested;
  bool old_version;
  bool formatted;
  struct pbl_vcard card;
  /** @endcond */
};

/**
 * @brief Initialize a parser.
 *
 * @param parser Parser.
 * @param fn Called with each card that ends, from @ref pbl_vcard_parser_feed.
 * @param arg Argument for @p fn.
 */
void pbl_vcard_parser_init(struct pbl_vcard_parser *parser, pbl_vcard_fn *fn, void *arg);

/**
 * @brief Give the next piece of the stream.
 *
 * @param parser Parser.
 * @param data Piece, cut anywhere.
 * @param len Its length, any.
 */
void pbl_vcard_parser_feed(struct pbl_vcard_parser *parser, const uint8_t *data, size_t len);

/**
 * @brief End the stream: a last line without its end still counts.
 *
 * A card that did not end is dropped. The parser is then ready for another stream.
 *
 * @param parser Parser.
 */
void pbl_vcard_parser_finish(struct pbl_vcard_parser *parser);

/**
 * @brief Give the name of a name in parts, as the @c N of a card has it.
 *
 * The parts are the family name, the given name and others, with semicolons in between: the
 * name is the given name and the family name, as the parser gives it for a card without @c FN,
 * with the same bounds.
 *
 * @param parts The parts, which are written over.
 * @param name Where to write the name and its terminator: @ref PBL_VCARD_NAME_MAX + 1 bytes.
 * @return Length of the name, 0 if there is none.
 */
size_t pbl_vcard_name_from_parts(char *parts, char *name);

/**
 * @brief Give a phone number as it is dialled: its digits, without what is only there to read.
 *
 * Spaces, dashes and brackets are left out. The @c + an international number starts with is
 * kept, and so are @c * and @c #, which make the codes of a network. What follows a pause or an
 * extension mark, dialled once the call is answered, is left out.
 *
 * @param number Number.
 * @param dialled Where to write it and its terminator: @p max + 1 bytes.
 * @param max Most characters to keep, the last ones of a longer number.
 * @return Number of characters written, 0 if the number has no digit.
 */
size_t pbl_vcard_number_dialled(const char *number, char *dialled, size_t max);

/**
 * @brief Tell whether two numbers, as they are dialled, are the same line.
 *
 * They are if they are equal, or if one is the other with where it is dialled from in front:
 * the code of a country, after a @c + or two zeros, with or without the zero that national
 * numbers start with, or one digit in front of a national number. Other than equal numbers
 * need @ref PBL_VCARD_NUMBER_SAME_MIN digits in common; a number with @c * or @c # only equals
 * itself.
 *
 * @param a A number, as @ref pbl_vcard_number_dialled gives it.
 * @param b Another one.
 * @return Whether they are the same.
 */
bool pbl_vcard_number_same(const char *a, const char *b);

/** @} */
