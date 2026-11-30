/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/vcard/vcard.h>

// What makes a name or a number be coded so that it only has plain characters
#define QUOTED_PRINTABLE "QUOTED-PRINTABLE"
// What is dialled once the call is answered follows one of these
#define PAUSE_MARKS ",;pPwWxX"

static char prv_upper(char c) {
  return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

// Whether a word is all there is in a text, whatever the case of its letters
static bool prv_is(const char *text, const char *word) {
  while (*text != '\0' && prv_upper(*text) == *word) {
    text++;
    word++;
  }

  return *text == '\0' && *word == '\0';
}

// Whether a word is somewhere in the first bytes of a text, whatever the case of its letters
static bool prv_has(const char *text, size_t len, const char *word) {
  const size_t word_len = strlen(word);

  for (size_t i = 0U; i + word_len <= len; i++) {
    size_t j = 0U;

    while (j < word_len && prv_upper(text[i + j]) == word[j]) {
      j++;
    }
    if (j == word_len) {
      return true;
    }
  }

  return false;
}

static int prv_hex(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  c = prv_upper(c);
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }

  return -1;
}

// The text of a value, or of the next part of a structured one, with what it escapes or codes
// undone. It is written over the value, which it is never longer than.
static char *prv_text(char **value, bool structured, bool quoted_printable) {
  char *text = *value;
  char *in = text;
  char *out = text;

  while (*in != '\0') {
    char c = *in++;

    if (quoted_printable && c == '=') {
      const int high = prv_hex(in[0]);
      const int low = high >= 0 ? prv_hex(in[1]) : -1;

      if (low >= 0) {
        in += 2;
        c = (char)(high << 4 | low);
        if (c == '\0') {
          continue;
        }
      } else if (in[0] == '\0' || in[1] == '\0') {
        // An escape the end of the line cut
        in += strlen(in);
        break;
      }
    } else if (c == '\\') {
      if (*in == '\0') {
        break;
      }
      c = *in++;
      if (c == 'n' || c == 'N') {
        c = ' ';
      }
    } else if (structured && c == ';') {
      break;
    }

    *out++ = c;
  }

  *value = in;
  *out = '\0';

  return text;
}

static bool prv_in(uint8_t byte, uint8_t first, uint8_t last) {
  return byte >= first && byte <= last;
}

// The length of the character of UTF-8 a text starts with, 0 if it is not one
static size_t prv_utf8_len(const uint8_t *text) {
  const uint8_t lead = text[0];
  uint8_t first = 0x80U;
  uint8_t last = 0xbfU;
  size_t len;

  if (lead < 0x80U) {
    return 1U;
  }
  if (prv_in(lead, 0xc2U, 0xdfU)) {
    len = 2U;
  } else if (prv_in(lead, 0xe0U, 0xefU)) {
    len = 3U;
    // Neither a longer form of a shorter character nor half of a surrogate pair
    first = lead == 0xe0U ? 0xa0U : 0x80U;
    last = lead == 0xedU ? 0x9fU : 0xbfU;
  } else if (prv_in(lead, 0xf0U, 0xf4U)) {
    len = 4U;
    first = lead == 0xf0U ? 0x90U : 0x80U;
    last = lead == 0xf4U ? 0x8fU : 0xbfU;
  } else {
    return 0U;
  }

  if (!prv_in(text[1], first, last)) {
    return 0U;
  }
  for (size_t i = 2U; i < len; i++) {
    if (!prv_in(text[i], 0x80U, 0xbfU)) {
      return 0U;
    }
  }

  return len;
}

// Copies a text without the spaces around it, control characters as spaces and what is not UTF-8
// as question marks, cut to what fits. Returns its length.
static size_t prv_copy(char *out, size_t max, char *text) {
  size_t len;

  for (char *c = text; *c != '\0';) {
    const size_t char_len = prv_utf8_len((const uint8_t *)c);

    if (char_len == 0U) {
      *c = '?';
    } else if ((uint8_t)*c < 0x20U || *c == 0x7f) {
      *c = ' ';
    }
    c += char_len != 0U ? char_len : 1U;
  }
  while (*text == ' ') {
    text++;
  }
  len = strlen(text);
  while (len > 0U && text[len - 1U] == ' ') {
    len--;
  }

  if (len > max) {
    // Not in the middle of a character, whose bytes after the first all look alike
    len = max;
    while (len > 0U && ((uint8_t)text[len] & 0xc0U) == 0x80U) {
      len--;
    }
  }

  memcpy(out, text, len);
  out[len] = '\0';

  return len;
}

// Keeps a name, if there is one. Returns whether there is.
static bool prv_set_name(struct pbl_vcard_parser *parser, char *name) {
  char kept[PBL_VCARD_NAME_MAX + 1U];

  if (prv_copy(kept, PBL_VCARD_NAME_MAX, name) == 0U) {
    return false;
  }
  strcpy(parser->card.name, kept);

  return true;
}

// The name of a name in parts: family name first, then given name; the other parts are left out
static size_t prv_parts_name(char *parts, bool quoted_printable, char *name) {
  char *family = prv_text(&parts, true, quoted_printable);
  char *given = prv_text(&parts, true, quoted_printable);
  size_t len = prv_copy(name, PBL_VCARD_NAME_MAX, given);

  if (len == 0U) {
    return prv_copy(name, PBL_VCARD_NAME_MAX, family);
  }
  if (len + 1U < PBL_VCARD_NAME_MAX) {
    const size_t family_len = prv_copy(&name[len + 1U], PBL_VCARD_NAME_MAX - len - 1U, family);

    if (family_len != 0U) {
      name[len] = ' ';
      len += 1U + family_len;
    }
  }

  return len;
}

size_t pbl_vcard_name_from_parts(char *parts, char *name) {
  return prv_parts_name(parts, false, name);
}

size_t pbl_vcard_number_dialled(const char *number, char *dialled, size_t max) {
  size_t len = 0U;
  bool has_digit = false;

  for (; *number != '\0' && max > 0U; number++) {
    const char c = *number;
    const bool digit = c >= '0' && c <= '9';

    if (digit || c == '*' || c == '#' || (c == '+' && len == 0U)) {
      if (len == max) {
        memmove(dialled, &dialled[1], --len);
      }
      dialled[len++] = c;
      has_digit = has_digit || digit;
    } else if (len > 0U && strchr(PAUSE_MARKS, c) != nullptr) {
      break;
    }
  }
  if (!has_digit) {
    len = 0U;
  }
  dialled[len] = '\0';

  return len;
}

// A number without what tells where it is dialled from: the sign or the zeros of an
// international one, or the zero of a national one
struct significant {
  const char *digits;
  size_t len;
  bool international;
};

static struct significant prv_significant(const char *dialled) {
  struct significant number = {.digits = dialled};

  if (dialled[0] == '+') {
    number.international = true;
    number.digits = &dialled[1];
  } else if (dialled[0] == '0' && dialled[1] == '0') {
    number.international = true;
    number.digits = &dialled[2];
  } else if (dialled[0] == '0') {
    number.digits = &dialled[1];
  }
  number.len = strlen(number.digits);

  return number;
}

bool pbl_vcard_number_same(const char *a, const char *b) {
  struct significant longer, shorter;
  const char *prefix;
  size_t prefix_len;

  if (strcmp(a, b) == 0) {
    return a[0] != '\0';
  }
  // A code of the network is only itself
  if (strpbrk(a, "*#") != nullptr || strpbrk(b, "*#") != nullptr) {
    return false;
  }

  longer = prv_significant(a);
  shorter = prv_significant(b);
  if (longer.len < shorter.len) {
    longer = prv_significant(b);
    shorter = prv_significant(a);
  }

  prefix = longer.digits;
  prefix_len = longer.len - shorter.len;
  if (shorter.len < PBL_VCARD_NUMBER_SAME_MIN ||
      memcmp(&prefix[prefix_len], shorter.digits, shorter.len) != 0) {
    return false;
  }
  if (prefix_len == 0U) {
    return true;
  }

  // What the longer one has more is where it is dialled from, which the shorter one leaves out
  if (shorter.international) {
    return false;
  }
  if (!longer.international) {
    return prefix_len == 1U;
  }
  // The code of a country, of up to three digits, and the zero some keep after it
  if (prefix[0] == '0' || prefix_len > 4U) {
    return false;
  }

  return prefix_len < 4U || prefix[3] == '0';
}

static void prv_add_number(struct pbl_vcard_parser *parser, char *number) {
  struct pbl_vcard *card = &parser->card;
  char dialled[2];

  if (card->num_numbers == PBL_VCARD_NUMBERS_MAX ||
      pbl_vcard_number_dialled(number, dialled, 1U) == 0U) {
    return;
  }

  (void)prv_copy(card->numbers[card->num_numbers++], PBL_VCARD_NUMBER_MAX, number);
}

// A whole line, group.NAME;parameters:value, of which the group and the parameters may miss
static void prv_line(struct pbl_vcard_parser *parser) {
  char *name = parser->line;
  char *value = nullptr;
  char *params;
  char *dot;
  bool quoted = false;
  bool quoted_printable;

  parser->line[parser->len] = '\0';
  parser->len = 0U;
  parser->truncated = false;

  // A parameter in quotes may hold a colon
  for (char *c = name; *c != '\0' && value == nullptr; c++) {
    if (*c == '"') {
      quoted = !quoted;
    } else if (*c == ':' && !quoted) {
      *c = '\0';
      value = c + 1;
    }
  }
  if (value == nullptr) {
    return;
  }

  params = strchr(name, ';');
  if (params != nullptr) {
    *params++ = '\0';
  } else {
    params = value - 1;
  }
  dot = strrchr(name, '.');
  if (dot != nullptr) {
    name = dot + 1;
  }

  if (prv_is(name, "BEGIN")) {
    if (!prv_is(value, "VCARD")) {
      return;
    }
    if (parser->in_card) {
      // A card inside the card, which is about someone else
      if (parser->nested < UINT8_MAX) {
        parser->nested++;
      }
      return;
    }
    parser->in_card = true;
    parser->old_version = false;
    parser->formatted = false;
    memset(&parser->card, 0, sizeof(parser->card));
    return;
  }
  if (!parser->in_card) {
    return;
  }
  if (parser->nested > 0U) {
    if (prv_is(name, "END") && prv_is(value, "VCARD")) {
      parser->nested--;
    }
    return;
  }

  quoted_printable = prv_has(params, strlen(params), QUOTED_PRINTABLE);
  if (prv_is(name, "END")) {
    if (prv_is(value, "VCARD")) {
      parser->fn(&parser->card, parser->arg);
      parser->in_card = false;
      parser->old_version = false;
    }
  } else if (prv_is(name, "VERSION")) {
    parser->old_version = strncmp(value, "2.1", 3U) == 0;
  } else if (prv_is(name, "FN")) {
    // The name as it is shown, which goes before the one in parts
    if (prv_set_name(parser, prv_text(&value, false, quoted_printable))) {
      parser->formatted = true;
    }
  } else if (prv_is(name, "N")) {
    if (!parser->formatted) {
      char kept[PBL_VCARD_NAME_MAX + 1U];

      if (prv_parts_name(value, quoted_printable, kept) != 0U) {
        strcpy(parser->card.name, kept);
      }
    }
  } else if (prv_is(name, "TEL")) {
    prv_add_number(parser, value);
  }
}

// Whether the line so far is coded so that it may go on after an equals sign at its end
static bool prv_soft_break(const struct pbl_vcard_parser *parser) {
  const char *colon = memchr(parser->line, ':', parser->len);

  if (parser->last != '=' || colon == nullptr) {
    return false;
  }

  return prv_has(parser->line, (size_t)(colon - parser->line), QUOTED_PRINTABLE);
}

void pbl_vcard_parser_init(struct pbl_vcard_parser *parser, pbl_vcard_fn *fn, void *arg) {
  memset(parser, 0, sizeof(*parser));
  parser->fn = fn;
  parser->arg = arg;
}

void pbl_vcard_parser_feed(struct pbl_vcard_parser *parser, const uint8_t *data, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    const char c = (char)data[i];

    if (parser->ended) {
      parser->ended = false;
      if (c == ' ' || c == '\t') {
        // The line goes on: the space is part of it in the old version, and is not since
        if (!parser->old_version) {
          continue;
        }
      } else {
        prv_line(parser);
      }
    }

    if (c == '\r' || c == '\0') {
      continue;
    }
    if (c == '\n') {
      if (!prv_soft_break(parser)) {
        parser->ended = true;
      } else if (!parser->truncated) {
        // The sign is the last of the line; of a line too long it was dropped with the rest
        parser->len--;
      }
      parser->last = '\0';
      continue;
    }

    parser->last = c;
    if (parser->len < sizeof(parser->line) - 1U) {
      parser->line[parser->len++] = c;
    } else {
      parser->truncated = true;
    }
  }
}

void pbl_vcard_parser_finish(struct pbl_vcard_parser *parser) {
  prv_line(parser);
  parser->ended = false;
  parser->last = '\0';
  parser->in_card = false;
  parser->nested = 0U;
  parser->old_version = false;
}
