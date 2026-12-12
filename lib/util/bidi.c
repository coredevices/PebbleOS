/* SPDX-FileCopyrightText: 2026 Ahmed Hussein */
/* SPDX-FileCopyrightText: 2026 Khalid Nuaim (kaluaim) */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/util/arabic_shaping.h>
#include <pbl/util/bidi.h>
#include <pbl/util/size.h>
#include <pbl/util/utf8_string.h>

// Bidirectional character classes, coarsened from UAX 9 to the ones that
// change the outcome for a single line of text.
typedef enum {
  BidiClassL,   // Strong left-to-right
  BidiClassR,   // Strong right-to-left
  BidiClassAL,  // Strong right-to-left Arabic letter, turns a following EN into AN
  BidiClassEN,  // European number
  BidiClassAN,  // Arabic-Indic number
  BidiClassES,  // European separator, binds two European numbers
  BidiClassCS,  // Common separator, binds two numbers of the same class
  BidiClassET,  // European terminator, binds to an adjacent European number
  BidiClassNSM, // Non-spacing mark, inherits the class of its base
  BidiClassB,   // Paragraph separator, ends the range direction is resolved over
  BidiClassON,  // Other neutral
} BidiClass;

// Mirrored pairs from the Unicode BidiMirroring table, limited to the ones
// that turn up in watch text.
typedef struct {
  uint16_t first;
  uint16_t second;
} BidiMirrorPair;

static const BidiMirrorPair s_mirror_pairs[] = {
  {0x0028, 0x0029}, // Parentheses
  {0x003C, 0x003E}, // Less-than, greater-than
  {0x005B, 0x005D}, // Square brackets
  {0x007B, 0x007D}, // Curly brackets
  {0x00AB, 0x00BB}, // Double angle quotation marks
  {0x2039, 0x203A}, // Single angle quotation marks
  {0x2045, 0x2046}, // Square brackets with quill
  {0x207D, 0x207E}, // Superscript parentheses
  {0x208D, 0x208E}, // Subscript parentheses
  {0x2264, 0x2265}, // Less-than or equal, greater-than or equal
};

#define MAX_MIRRORED_CODEPOINT 0x2265

static BidiClass prv_ascii_class(uint32_t cp) {
  if (cp >= '0' && cp <= '9') {
    return BidiClassEN;
  }
  if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
    return BidiClassL;
  }
  switch (cp) {
    case '\n':
    case '\r':
      return BidiClassB;
    case '#':
    case '$':
    case '%':
      return BidiClassET;
    case '+':
    case '-':
      return BidiClassES;
    case ',':
    case '.':
    case '/':
    case ':':
      return BidiClassCS;
    default:
      return BidiClassON;
  }
}

//! Non-spacing marks across every block this engine can meet. A mark must never
//! resolve on its own: W1 gives it the class of its base, and the reversal keeps
//! it behind that base. Kept in one place so a new block cannot be half-covered.
static bool prv_is_combining_mark(uint32_t cp) {
  return (cp >= 0x0300 &&
          cp <=
              0x036F) || // Combining diacritical marks
                         // Hebrew points and cantillation, minus the punctuation sharing the range
         (cp >= 0x0591 && cp <= 0x05C7 && cp != 0x05BE && cp != 0x05C0 && cp != 0x05C3 &&
          cp != 0x05C6) ||
         (cp >= 0x0610 && cp <= 0x061A) || // Arabic honorifics
         (cp >= 0x064B && cp <= 0x065F) || // Arabic harakat
         (cp == 0x0670) || (cp >= 0x06D6 && cp <= 0x06DC) || (cp >= 0x06DF && cp <= 0x06E4) ||
         (cp >= 0x06E7 && cp <= 0x06E8) || (cp >= 0x06EA && cp <= 0x06ED) ||
         (cp >= 0x0730 && cp <= 0x074A) ||                   // Syriac points
         (cp >= 0x07A6 && cp <= 0x07B0) ||                   // Thaana vowel signs
         (cp >= 0x07EB && cp <= 0x07F3) || (cp == 0x07FD) || // NKo marks
         (cp >= 0x0898 && cp <= 0x089F) ||                   // Arabic Extended-B marks
         (cp >= 0x08CA && cp <= 0x08E1) || (cp >= 0x08E3 && cp <= 0x08FF) ||
         (cp >= 0x1AB0 && cp <= 0x1AFF) || // Combining marks extended
         (cp >= 0x1DC0 && cp <= 0x1DFF) || // Combining marks supplement
         (cp >= 0x20D0 && cp <= 0x20FF) || // Combining marks for symbols
         (cp >= 0xFE00 && cp <= 0xFE0F) || // Variation selectors
         (cp >= 0xFE20 && cp <= 0xFE2F);   // Combining half marks
}

static BidiClass prv_class(uint32_t cp) {
  if (cp < 0x0080) {
    return prv_ascii_class(cp);
  }
  if (prv_is_combining_mark(cp)) {
    return BidiClassNSM;
  }
  if (cp >= 0x0590 && cp <= 0x05FF) { // Hebrew
    return BidiClassR;
  }
  if (cp >= 0x0600 && cp <= 0x06FF) { // Arabic
    if ((cp >= 0x0600 && cp <= 0x0605) || (cp >= 0x0660 && cp <= 0x0669) || cp == 0x066B ||
        cp == 0x066C || cp == 0x06DD) {
      return BidiClassAN;
    }
    if (cp >= 0x06F0 && cp <= 0x06F9) { // Extended Arabic-Indic digits
      return BidiClassEN;
    }
    if (cp == 0x060C) { // Arabic comma
      return BidiClassCS;
    }
    if (cp == 0x0609 || cp == 0x060A || cp == 0x066A) { // Per mille, per ten thousand, percent
      return BidiClassET;
    }
    return BidiClassAL;
  }
  if (cp >= 0x0700 && cp <= 0x08FF) { // Syriac, Thaana, NKo, Arabic Extended-A/B
    // These blocks carry Arabic number signs among their letters.
    if (cp == 0x0890 || cp == 0x0891 || cp == 0x08E2) {
      return BidiClassAN;
    }
    // NKo, Samaritan and Mandaic are R; the rest are Arabic-script letters.
    if (cp >= 0x07C0 && cp <= 0x085F) {
      return BidiClassR;
    }
    return BidiClassAL;
  }
  if (cp >= 0xFB1D && cp <= 0xFB4F) {
    return BidiClassR; // Hebrew presentation forms
  }
  if ((cp >= 0xFB50 && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFC)) {
    return BidiClassAL; // Arabic presentation forms
  }
  switch (cp) {
    case 0x00A0: // No-break space
      return BidiClassCS;
    case 0x00B0: // Degree sign
    case 0x00B1: // Plus-minus sign
    case 0x20AC: // Euro sign
      return BidiClassET;
    case 0x2212: // Minus sign
      return BidiClassES;
    case 0x200E: // Left-to-right mark
      return BidiClassL;
    case 0x200F: // Right-to-left mark
      return BidiClassR;
    default:
      break;
  }
  if (cp >= 0x00A1 && cp <= 0x00BF) { // Latin-1 punctuation and symbols
    return BidiClassON;
  }
  if (cp >= 0x2000 && cp <= 0x2BFF) { // Punctuation, symbols, arrows, math
    return BidiClassON;
  }
  if (cp >= 0x1F100 && cp <= 0x1FAFF) { // Enclosed alphanumerics, emoji and pictographs
    return BidiClassON;
  }
  return BidiClassL;
}

static bool prv_is_regional_indicator(uint32_t cp) {
  return (cp >= 0x1F1E6) && (cp <= 0x1F1FF);
}

//! Decode the codepoint at @p pos and return its class, setting @p next to the
//! following codepoint. @p next is NULL when nothing could be decoded.
static BidiClass prv_class_at(const uint8_t *pos, const uint8_t *end, uint8_t **next) {
  *next = nullptr;
  if (pos == nullptr || pos >= end || *pos == '\0') {
    return BidiClassON;
  }

  uint32_t cp = pbl_utf8_peek_codepoint((uint8_t *)pos, next);
  if (cp == 0 || *next == nullptr || *next > end) {
    *next = nullptr;
    return BidiClassON;
  }
  return prv_class(cp);
}

//! Direction a class contributes when a neutral looks at it (N1). Numbers act
//! as right-to-left for this purpose even though they are laid out the other way.
static bool prv_side_is_rtl(BidiClass cls) {
  return (cls == BidiClassR) || (cls == BidiClassAL) || (cls == BidiClassEN) ||
         (cls == BidiClassAN);
}

static bool prv_class_has_side(BidiClass cls) {
  return (cls == BidiClassL) || prv_side_is_rtl(cls);
}

//! Strong class before @p pos (L, R or AL), or the class the start of the
//! paragraph stands for when nothing strong precedes it. Feeds W2, which turns
//! a European number after an Arabic letter into an Arabic number, and W7,
//! which gives one after Latin text that text's direction.
static BidiClass prv_prev_strong(const uint8_t *line_start, const uint8_t *pos, const uint8_t *end,
                                 bool para_is_rtl) {
  uint8_t *cur = (uint8_t *)pos;
  while (cur > line_start) {
    cur = pbl_utf8_get_previous((uint8_t *)line_start, cur);
    if (cur == nullptr) {
      break;
    }
    uint8_t *next = nullptr;
    BidiClass cls = prv_class_at(cur, end, &next);
    if (next == nullptr) {
      break;
    }
    if ((cls == BidiClassL) || (cls == BidiClassR) || (cls == BidiClassAL)) {
      return cls;
    }
    if (cls == BidiClassB) {
      break;
    }
  }
  return para_is_rtl ? BidiClassR : BidiClassL;
}

//! W7: true when the strong character before a European number is left-to-right,
//! so the number stops acting as right-to-left towards the neutrals around it.
static bool prv_number_follows_ltr(const uint8_t *line_start, const uint8_t *pos,
                                   const uint8_t *end, bool para_is_rtl) {
  return prv_prev_strong(line_start, pos, end, para_is_rtl) == BidiClassL;
}

//! W2: true when the strong character before a European number is an Arabic
//! letter, which makes it an Arabic number: separators still bind (W4) but
//! terminators (W5) and the plus and minus signs no longer do.
static bool prv_number_follows_arabic(const uint8_t *line_start, const uint8_t *pos,
                                      const uint8_t *end, bool para_is_rtl) {
  return prv_prev_strong(line_start, pos, end, para_is_rtl) == BidiClassAL;
}

//! Direction the class at @p pos contributes to a neighbouring neutral, with W7
//! applied to European numbers.
static bool prv_resolved_side_is_rtl(const uint8_t *line_start, const uint8_t *pos,
                                     const uint8_t *end, bool para_is_rtl, BidiClass cls) {
  if (cls == BidiClassEN) {
    return !prv_number_follows_ltr(line_start, pos, end, para_is_rtl);
  }
  return prv_side_is_rtl(cls);
}

//! Direction of the last strong class or number before @p pos.
static bool prv_prev_side(const uint8_t *line_start, const uint8_t *pos, const uint8_t *end,
                          bool para_is_rtl, bool *is_rtl) {
  uint8_t *cur = (uint8_t *)pos;
  while (cur > line_start) {
    cur = pbl_utf8_get_previous((uint8_t *)line_start, cur);
    if (cur == nullptr) {
      break;
    }
    uint8_t *next = nullptr;
    BidiClass cls = prv_class_at(cur, end, &next);
    if ((next == nullptr) || (cls == BidiClassB)) {
      break;
    }
    if (prv_class_has_side(cls)) {
      *is_rtl = prv_resolved_side_is_rtl(line_start, cur, end, para_is_rtl, cls);
      return true;
    }
  }
  return false;
}

//! Direction of the first strong class or number at or after @p pos.
static bool prv_next_side(const uint8_t *line_start, const uint8_t *pos, const uint8_t *end,
                          bool para_is_rtl, bool *is_rtl) {
  uint8_t *cur = (uint8_t *)pos;
  while (cur < end && *cur != '\0') {
    uint8_t *next = nullptr;
    BidiClass cls = prv_class_at(cur, end, &next);
    if ((next == nullptr) || (cls == BidiClassB)) {
      break;
    }
    if (prv_class_has_side(cls)) {
      *is_rtl = prv_resolved_side_is_rtl(line_start, cur, end, para_is_rtl, cls);
      return true;
    }
    cur = next;
  }
  return false;
}

static uint8_t *prv_skip_terminators(uint8_t *pos, const uint8_t *end) {
  uint8_t *cur = pos;
  while (cur < end && *cur != '\0') {
    uint8_t *next = nullptr;
    if (prv_class_at(cur, end, &next) != BidiClassET || next == nullptr) {
      break;
    }
    cur = next;
  }
  return cur;
}

//! Consume a number along with the separators and terminators that bind to it
//! (UAX 9 W4-W6). @p pos must point at a digit of class @p num_cls. After an
//! Arabic letter (@p after_arabic) W2 makes European digits Arabic numbers, so
//! both kinds of digit join and the Arabic-number rules apply.
static uint8_t *prv_scan_number(uint8_t *pos, const uint8_t *end, BidiClass num_cls,
                                bool after_arabic) {
  const bool european = (num_cls == BidiClassEN) && !after_arabic;
  uint8_t *cur = pos;
  bool after_digit = true;
  while (cur < end && *cur != '\0') {
    uint8_t *next = nullptr;
    BidiClass cls = prv_class_at(cur, end, &next);
    if (next == nullptr) {
      break;
    }
    const bool is_digit =
        (cls == num_cls) || (after_arabic && ((cls == BidiClassEN) || (cls == BidiClassAN)));
    if (is_digit || cls == BidiClassNSM) {
      after_digit = true;
      cur = next;
      continue;
    }
    // W4: a separator surrounded by numbers of the same class joins them. W4
    // runs before W5, so a separator that follows a terminator does not.
    if ((cls == BidiClassCS) || (cls == BidiClassES && european)) {
      uint8_t *after = nullptr;
      const BidiClass after_cls = prv_class_at(next, end, &after);
      const bool after_is_digit =
          (after_cls == num_cls) ||
          (after_arabic && ((after_cls == BidiClassEN) || (after_cls == BidiClassAN)));
      if (after_digit && after_is_digit && after != nullptr) {
        cur = after;
        continue;
      }
      break;
    }
    // W5: terminators next to a European number join it.
    if (cls == BidiClassET && european) {
      after_digit = false;
      cur = next;
      continue;
    }
    break;
  }
  return cur;
}

//! Class a non-spacing mark inherits (UAX 9 W1). A mark takes the class of the
//! character it follows, or Other Neutral when nothing precedes it.
static BidiClass prv_inherited_class(const uint8_t *line_start, const uint8_t *pos,
                                     const uint8_t *end) {
  uint8_t *cur = (uint8_t *)pos;
  while (cur > line_start) {
    cur = pbl_utf8_get_previous((uint8_t *)line_start, cur);
    if (cur == nullptr) {
      break;
    }
    uint8_t *next = nullptr;
    BidiClass cls = prv_class_at(cur, end, &next);
    if (next == nullptr) {
      break;
    }
    if (cls != BidiClassNSM) {
      return cls;
    }
  }
  return BidiClassON;
}

//! Embedding level for a resolved direction (UAX 9 I1/I2). Right-to-left is
//! always level 1 here; left-to-right sits at 0 in an LTR paragraph and at 2
//! when it is embedded inside an RTL one.
static uint8_t prv_level_for_dir(bool is_rtl, bool para_is_rtl) {
  if (is_rtl) {
    return 1;
  }
  return para_is_rtl ? 2 : 0;
}

//! Resolve the direction of the span starting at @p pos and report where it
//! ends. A span is one strong character, a number with its weak neighbours, or
//! a stretch of neutrals resolved together.
static bool prv_resolve_span(const uint8_t *line_start, uint8_t *pos, const uint8_t *end,
                             bool para_is_rtl, uint8_t *span_level, uint8_t **span_end) {
  uint8_t *next = nullptr;
  BidiClass cls = prv_class_at(pos, end, &next);
  if (next == nullptr) {
    return false;
  }

  // W1: a mark joins whatever it follows, so it never splits off on its own.
  if (cls == BidiClassNSM) {
    cls = prv_inherited_class(line_start, pos, end);
  }

  switch (cls) {
    case BidiClassL:
      *span_level = prv_level_for_dir(false, para_is_rtl);
      *span_end = next;
      return true;
    case BidiClassR:
    case BidiClassAL:
      *span_level = 1;
      *span_end = next;
      return true;
    case BidiClassAN:
      // Arabic numbers sit one level inside their surroundings either way.
      *span_level = 2;
      *span_end = prv_scan_number(pos, end, cls,
                                  prv_number_follows_arabic(line_start, pos, end, para_is_rtl));
      return true;
    case BidiClassEN: {
      // W7 already turned a number after Latin text into L, so it belongs at
      // the paragraph's own level rather than nested inside an RTL region.
      const BidiClass strong = prv_prev_strong(line_start, pos, end, para_is_rtl);
      *span_level = (strong == BidiClassL) ? prv_level_for_dir(false, para_is_rtl) : 2;
      *span_end = prv_scan_number(pos, end, cls, strong == BidiClassAL);
      return true;
    }
    case BidiClassB:
      // A paragraph separator stands on its own at the paragraph direction.
      *span_level = prv_level_for_dir(para_is_rtl, para_is_rtl);
      *span_end = next;
      return true;
    default:
      break;
  }

  // A terminator run directly ahead of a European number belongs to it (W5),
  // unless W2 made that number Arabic.
  if (cls == BidiClassET) {
    uint8_t *number = prv_skip_terminators(pos, end);
    uint8_t *after = nullptr;
    if (prv_class_at(number, end, &after) == BidiClassEN && after != nullptr &&
        !prv_number_follows_arabic(line_start, number, end, para_is_rtl)) {
      *span_level = prv_number_follows_ltr(line_start, number, end, para_is_rtl)
                        ? prv_level_for_dir(false, para_is_rtl)
                        : 2;
      *span_end = prv_scan_number(number, end, BidiClassEN, false);
      return true;
    }
  }

  // Neutral stretch, up to the next strong character or number.
  uint8_t *stretch_end = pos;
  while (stretch_end < end && *stretch_end != '\0') {
    uint8_t *stretch_next = nullptr;
    BidiClass stretch_cls = prv_class_at(stretch_end, end, &stretch_next);
    if (stretch_next == nullptr || prv_class_has_side(stretch_cls) || (stretch_cls == BidiClassB)) {
      break;
    }
    if (stretch_cls == BidiClassET) {
      uint8_t *number = prv_skip_terminators(stretch_end, end);
      uint8_t *after = nullptr;
      if (prv_class_at(number, end, &after) == BidiClassEN && after != nullptr &&
          !prv_number_follows_arabic(line_start, number, end, para_is_rtl)) {
        break;
      }
      // The whole terminator run is neutral, so step over it at once.
      stretch_next = number;
    }
    stretch_end = stretch_next;
  }
  if (stretch_end == pos) {
    stretch_end = next;
  }

  // N1: neutrals between two runs of the same direction take that direction.
  // N2: otherwise they take the paragraph direction.
  bool before_is_rtl = false;
  bool after_is_rtl = false;
  const bool has_before = prv_prev_side(line_start, pos, end, para_is_rtl, &before_is_rtl);
  const bool has_after = prv_next_side(line_start, stretch_end, end, para_is_rtl, &after_is_rtl);

  const bool resolved_is_rtl =
      (has_before && has_after && (before_is_rtl == after_is_rtl)) ? before_is_rtl : para_is_rtl;
  *span_level = prv_level_for_dir(resolved_is_rtl, para_is_rtl);
  *span_end = stretch_end;
  return true;
}

bool pbl_bidi_is_needed(const uint8_t *start, const uint8_t *end) {
  if (start == nullptr || end == nullptr || start >= end) {
    return false;
  }

  // Raw byte scan over the lead bytes of every block prv_class() calls
  // strong right-to-left, so the gate and the class table agree. Continuation
  // bytes are 0x80-0xBF and never match a lead tested here, so scanning byte by
  // byte is safe and pure-ASCII text costs one comparison per byte.
  for (const uint8_t *ptr = start; ptr < end && *ptr != '\0'; ptr++) {
    const uint8_t lead = *ptr;
    const uint8_t next = ((ptr + 1) < end) ? ptr[1] : 0;

    if (lead == 0xD6) {
      // U+0590 upwards is Hebrew; Armenian shares this lead byte below it.
      if (next >= 0x90) {
        return true;
      }
      continue;
    }
    if (lead >= 0xD7 && lead <= 0xDF) {
      return true; // U+05C0-U+07FF: Hebrew, Arabic, Syriac, Thaana, NKo
    }
    if ((lead == 0xE0) && (next >= 0xA0) && (next <= 0xA3)) {
      return true; // U+0800-U+08FF: Samaritan, Mandaic, Arabic Extended-A/B
    }
    if ((lead == 0xEF) &&
        (((next >= 0xAC) && (next <= 0xB7)) || ((next >= 0xB9) && (next <= 0xBB)))) {
      return true; // U+FB1D-U+FDFF and U+FE70-U+FEFC presentation forms
    }
  }

  return false;
}

bool pbl_bidi_paragraph_is_rtl(const uint8_t *start, const uint8_t *end) {
  if (start == nullptr || end == nullptr || start >= end) {
    return false;
  }

  uint8_t *ptr = (uint8_t *)start;
  while (ptr < end && *ptr != '\0') {
    uint8_t *next = nullptr;
    BidiClass cls = prv_class_at(ptr, end, &next);
    if (next == nullptr) {
      break;
    }
    if (cls == BidiClassB) {
      break;
    }
    if (cls == BidiClassL) {
      return false;
    }
    if ((cls == BidiClassR) || (cls == BidiClassAL)) {
      return true;
    }
    ptr = next;
  }

  return false;
}

uint8_t *pbl_bidi_next_run(const uint8_t *line_start, uint8_t *pos, const uint8_t *end,
                           bool para_is_rtl, uint8_t *run_level) {
  if (line_start == nullptr || pos == nullptr || end == nullptr || run_level == nullptr ||
      pos >= end) {
    return pos;
  }

  uint8_t level = prv_level_for_dir(para_is_rtl, para_is_rtl);
  uint8_t *cur = nullptr;
  if (!prv_resolve_span(line_start, pos, end, para_is_rtl, &level, &cur)) {
    return pos;
  }
  *run_level = level;

  // The separator itself is the whole run: resolving already stepped past it,
  // so the check below would otherwise look at the next paragraph's first
  // character and let the run continue across the break.
  uint8_t *first = nullptr;
  if (prv_class_at(pos, end, &first) == BidiClassB) {
    return cur;
  }

  while (cur < end && *cur != '\0') {
    uint8_t *peek = nullptr;
    if (prv_class_at(cur, end, &peek) == BidiClassB) {
      break;
    }
    uint8_t span_level = 0;
    uint8_t *span_end = nullptr;
    if (!prv_resolve_span(line_start, cur, end, para_is_rtl, &span_level, &span_end)) {
      break;
    }
    if (span_level != level || span_end <= cur) {
      break;
    }
    cur = span_end;
  }

  return cur;
}

uint32_t pbl_bidi_mirror_codepoint(uint32_t cp) {
  if (cp > MAX_MIRRORED_CODEPOINT) {
    return cp;
  }

  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_mirror_pairs); i++) {
    if (s_mirror_pairs[i].first == cp) {
      return s_mirror_pairs[i].second;
    }
    if (s_mirror_pairs[i].second == cp) {
      return s_mirror_pairs[i].first;
    }
  }

  return cp;
}

size_t pbl_bidi_reverse_run(const uint8_t *src, size_t src_len, uint8_t *dest, size_t dest_size) {
  if (dest == nullptr || dest_size == 0) {
    return 0;
  }
  dest[0] = '\0';
  if (src == nullptr || src_len == 0) {
    return 0;
  }

  // Bound the input to the first null byte or undecodable sequence.
  const uint8_t *limit = src + src_len;
  const uint8_t *end = src;
  while (end < limit && *end != '\0') {
    uint8_t *next = nullptr;
    uint32_t cp = pbl_utf8_peek_codepoint((uint8_t *)end, &next);
    if (cp == 0 || next == nullptr || next > limit) {
      break;
    }
    end = next;
  }

  size_t dest_offset = 0;
  const uint8_t *tail = end;
  while (tail > src) {
    const uint8_t *base = pbl_utf8_get_previous((uint8_t *)src, (uint8_t *)tail);
    if (base == nullptr) {
      break;
    }

    // Combining marks are emitted after the base they attach to, so a cluster
    // keeps its logical order inside the reversed run.
    while (base > src) {
      uint8_t *next = nullptr;
      uint32_t cp = pbl_utf8_peek_codepoint((uint8_t *)base, &next);
      if (cp == 0 || next == nullptr || prv_class(cp) != BidiClassNSM) {
        break;
      }
      const uint8_t *prev = pbl_utf8_get_previous((uint8_t *)src, (uint8_t *)base);
      if (prev == nullptr) {
        break;
      }
      base = prev;
    }

    // A flag is a pair of regional indicators, paired from the start of the
    // sequence the way the renderer pairs them. Step back onto the first member
    // when this one completes a pair, so the pair still names the same country
    // once the run has been reversed. An odd trailing indicator stands alone.
    uint8_t *base_next = nullptr;
    if (prv_is_regional_indicator(pbl_utf8_peek_codepoint((uint8_t *)base, &base_next)) &&
        (base_next != nullptr)) {
      size_t preceding = 0;
      const uint8_t *scan = base;
      while (scan > src) {
        const uint8_t *prev = pbl_utf8_get_previous((uint8_t *)src, (uint8_t *)scan);
        uint8_t *prev_next = nullptr;
        if ((prev == nullptr) ||
            !prv_is_regional_indicator(pbl_utf8_peek_codepoint((uint8_t *)prev, &prev_next)) ||
            (prev_next == nullptr)) {
          break;
        }
        preceding++;
        scan = prev;
      }
      if ((preceding % 2) == 1) {
        const uint8_t *pair_start = pbl_utf8_get_previous((uint8_t *)src, (uint8_t *)base);
        if (pair_start != nullptr) {
          base = pair_start;
        }
      }
    }

    const size_t cluster_len = (size_t)(tail - base);
    if ((dest_offset + cluster_len) >= dest_size) {
      break;
    }
    memcpy(dest + dest_offset, base, cluster_len);
    dest_offset += cluster_len;
    tail = base;
  }

  dest[dest_offset] = '\0';
  return dest_offset;
}

bool pbl_bidi_contains_arabic(const uint8_t *start, const uint8_t *end) {
  if (start == nullptr || end == nullptr || start >= end) {
    return false;
  }

  uint8_t *ptr = (uint8_t *)start;
  while (ptr < end && *ptr != '\0') {
    uint8_t *next = nullptr;
    uint32_t cp = pbl_utf8_peek_codepoint(ptr, &next);
    if (cp == 0 || next == nullptr) {
      break;
    }
    if (pbl_arabic_is_shapeable(cp)) {
      return true;
    }
    ptr = next;
  }

  return false;
}
