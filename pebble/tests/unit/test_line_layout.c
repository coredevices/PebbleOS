/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/iterator.h>
#include <pbl/util/size.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/graphics/fonts/codepoint.h>
#include <pebble/graphics/text/layout_private.h>
#include <stubs_text_resources.h>

// 你好, or "hello"
#define NIHAO "\xe4\xbd\xa0\xe5\xa5\xbd"
// WORD_JOIN codepoints added between each character to prevent
// this word from being broken up between lines
#define NIHAO_JOINED "\xe4\xbd\xa0\xe2\x81\xa0\xe5\xa5\xbd"
// 你好吗 or "how are you", joined
#define NIHAOMA_JOINED "\xe4\xbd\xa0\xe2\x81\xa0\xe5\xa5\xbd\xe2\x81\xa0\xe5\x90\x97"

///////////////////////////////////////////////////////////
// Stubs

#include <stubs_app_state.h>

///////////////////////////////////////////////////////////
// Fakes

static GTextContext s_ctx;
static FrameBuffer s_fb;
static Codepoint s_wide_cp;
static Codepoint s_missing_cp;
static Codepoint s_drawn[16];
static size_t s_num_drawn;

size_t framebuffer_get_size_bytes(FrameBuffer *f) {
  return FRAMEBUFFER_SIZE_BYTES;
}

///////////////////////////////////////////////////////////
// Tests

PBL_TEST_SETUP(line_layout) {
  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
  s_wide_cp = 0;
  s_missing_cp = 0;
  s_num_drawn = 0;
}

void line_reset(Line *line, uint8_t *start) {
  line->start = start;
  line->origin = GPoint(0, 0);
  line->height_px = 0;
  line->width_px = 0;
  line->suffix_codepoint = 0;
}

// Overrides of the default stubs, for the tests that need glyphs to differ
int8_t text_resources_get_glyph_horiz_advance(FontCache *font_cache, Codepoint codepoint,
                                              FontInfo *fontinfo) {
  if (codepoint_is_zero_width(codepoint)) {
    return 0;
  }
  if (codepoint == '\n') {
    return 5;
  }
  return (codepoint == s_wide_cp) ? 3 * HORIZ_ADVANCE_PX : HORIZ_ADVANCE_PX;
}

bool text_resources_has_glyph(FontCache *font_cache, Codepoint codepoint, FontInfo *fontinfo) {
  return codepoint != s_missing_cp;
}

void render_glyph(GContext *ctx, uint32_t codepoint, FontInfo *font, GRect cursor) {
  pbl_test_assert(s_num_drawn < PBL_ARRAY_SIZE(s_drawn));
  s_drawn[s_num_drawn++] = codepoint;
}

typedef void (*CharVisitorCallback)(GContext *ctx, const TextBoxParams *const text_box_params,
                                    Line *line, GRect cursor, const Codepoint codepoint);
uint8_t *walk_line(GContext *ctx, Line *line, const TextBoxParams *const text_box_params,
                   CharVisitorCallback char_visitor_cb);
void render_chars_char_visitor_cb(GContext *ctx, const TextBoxParams *const text_box_params,
                                  Line *line, GRect cursor, const Codepoint codepoint);
void update_dimensions_char_visitor_cb(GContext *ctx, const TextBoxParams *const text_box_params,
                                       Line *line, GRect cursor, const Codepoint codepoint);

// A letter whose contextual form is not in the font is measured and drawn as
// the plain letter.
PBL_TEST(line_layout, missing_arabic_form_uses_base_letter) {
  s_missing_cp = 0xFE91; // Beh initial
  s_wide_cp = 0x0628;    // Beh

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds =
      pbl_utf8_get_bounds(&success, "\xD8\xA8\xD8\xB1"); // Beh Reh
  pbl_test_assert(success);
  const TextBoxParams text_box_params = {
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){10 * HORIZ_ADVANCE_PX, 11}}
  };

  Word word = {};
  pbl_test_assert(word_init(&s_ctx.gcontext, &word, &text_box_params, utf8_bounds.start));
  pbl_test_assert_eq(word.width_px, 4 * HORIZ_ADVANCE_PX);

  Line line = {.start = utf8_bounds.start, .width_px = word.width_px, .height_px = 11};
  walk_line(&s_ctx.gcontext, &line, &text_box_params, render_chars_char_visitor_cb);
  pbl_test_assert_eq(s_num_drawn, 2);
  pbl_test_assert_eq(s_drawn[0], 0xFEAE); // Reh final
  pbl_test_assert_eq(s_drawn[1], 0x0628);
}

// Farsi Yeh, ZWNJ, Reh: the ZWNJ breaks the join, so Reh is drawn isolated and
// must be measured so, both as a word and in a line with an ellipsis.
PBL_TEST(line_layout, zwnj_breaks_join_when_measuring) {
  s_wide_cp = 0xFEAD; // Reh isolated

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds =
      pbl_utf8_get_bounds(&success, "\xDB\x8C\xE2\x80\x8C\xD8\xB1");
  pbl_test_assert(success);
  const TextBoxParams text_box_params = {
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){10 * HORIZ_ADVANCE_PX, 11}}
  };

  Word word = {};
  pbl_test_assert(word_init(&s_ctx.gcontext, &word, &text_box_params, utf8_bounds.start));
  pbl_test_assert_eq(word.width_px, 4 * HORIZ_ADVANCE_PX);

  Line line = {
    .start = utf8_bounds.start,
    .max_width_px = text_box_params.box.size.w,
    .height_px = 11,
    .suffix_codepoint = ELLIPSIS_CODEPOINT
  };
  walk_line(&s_ctx.gcontext, &line, &text_box_params, update_dimensions_char_visitor_cb);
  pbl_test_assert_eq(line.width_px, 5 * HORIZ_ADVANCE_PX);

  walk_line(&s_ctx.gcontext, &line, &text_box_params, render_chars_char_visitor_cb);
  pbl_test_assert_eq(s_num_drawn, 3);
  pbl_test_assert_eq(s_drawn[0], 0xFEAD);
  pbl_test_assert_eq(s_drawn[1], 0xFBFC); // Farsi Yeh isolated
  pbl_test_assert_eq(s_drawn[2], ELLIPSIS_CODEPOINT);
}

// The line-width (measurement) pass must count a Lam-Alef ligature as one glyph,
// like the render pass. "بلا" is three codepoints (Beh, Lam, Alef) but the
// Lam-Alef collapses into one glyph, so the line is two advances wide, not
// three. Before the measurement path was made ligature-aware it counted three,
// inflating line width and triggering premature ellipsis on Arabic lines.
PBL_TEST(line_layout, lam_alef_width_counts_ligature_once) {
  Iterator word_iter = ITERATOR_EMPTY;
  WordIterState word_iter_state = WORD_ITER_STATE_EMPTY;
  Line line = {};

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds =
      pbl_utf8_get_bounds(&success, "\xD8\xA8\xD9\x84\xD8\xA7"); // بلا
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){5 * HORIZ_ADVANCE_PX + 1, 11}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  // Beh + (Lam-Alef ligature) == 2 advances, not the three raw codepoints.
  pbl_test_assert(line.width_px == 2 * HORIZ_ADVANCE_PX);
}

// A harakat is transparent for the width pass too: the Lam-Alef ligates across
// the mark, matching the renderer. "بلَا" (Beh Lam FATHA Alef) is four codepoints
// but measures three advances -- Beh + (Lam-Alef ligature) + the fatha -- not
// four. Without transparent-aware measurement the mark broke the ligature.
PBL_TEST(line_layout, lam_alef_width_transparent_to_harakat) {
  Iterator word_iter = ITERATOR_EMPTY;
  WordIterState word_iter_state = WORD_ITER_STATE_EMPTY;
  Line line = {};

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds =
      pbl_utf8_get_bounds(&success, "\xD8\xA8\xD9\x84\xD9\x8E\xD8\xA7"); // بلَا
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){6 * HORIZ_ADVANCE_PX + 1, 11}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);
}

PBL_TEST(line_layout, test_line_add_word_no_overflow) {
  // Allocate mutable types
  Iterator word_iter = ITERATOR_EMPTY;
  WordIterState word_iter_state = WORD_ITER_STATE_EMPTY;
  Line line = {};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "Foo bar");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){7 * HORIZ_ADVANCE_PX + 1, 11}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 7 * HORIZ_ADVANCE_PX);

  // Should not have room for another word
  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
}

PBL_TEST(line_layout, test_line_add_word_exact_bounds) {
  // Allocate mutable types
  Iterator word_iter = ITERATOR_EMPTY;
  WordIterState word_iter_state = WORD_ITER_STATE_EMPTY;
  Line line = {};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "Foo bar");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){7 * HORIZ_ADVANCE_PX, 10}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 7 * HORIZ_ADVANCE_PX);

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
}

PBL_TEST(line_layout, test_line_add_word_horizontal_overflow) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};
  Line line = (Line){};

  // Allocate immutable types
  bool success = false;

  const char *sentence = "Foo bar";
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, sentence);
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    // Width for first word only:
    .box = (GRect){(GPoint){0, 0}, (GSize){3 * HORIZ_ADVANCE_PX, 10}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
}

PBL_TEST(line_layout, test_line_add_word_ideographs) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};
  Line line = (Line){};

  // Allocate immutable types
  bool success = false;

  const char *sentence = NIHAO_JOINED NIHAO NIHAOMA_JOINED NIHAO_JOINED NIHAO_JOINED;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, sentence);
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    // Width for first word only:
    .box = (GRect){(GPoint){0, 0}, (GSize){3 * HORIZ_ADVANCE_PX, 10}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 2 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  // reset line
  line = (Line){};
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 1 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 1 * HORIZ_ADVANCE_PX);

  // reset line
  line = (Line){};
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 3 * HORIZ_ADVANCE_PX);

  // reset line
  line = (Line){};
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  pbl_test_assert(
      line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 2 * HORIZ_ADVANCE_PX);

  pbl_test_assert(iter_next(&word_iter));

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == 2 * HORIZ_ADVANCE_PX);

  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
  pbl_test_assert(
      !line_add_word(&s_ctx.gcontext, &line, &word_iter_state.current, &text_box_params));
}

//! Multi-line, multi-word, multi-hyphenation
PBL_TEST(line_layout, test_line_add_words_multi_line) {
  // Allocate mutable types
  Iterator word_iter = ITERATOR_EMPTY;
  WordIterState word_iter_state = WORD_ITER_STATE_EMPTY;
  Line line = {};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds =
      pbl_utf8_get_bounds(&success, "Foo b\n\n\nar \nanimalstyle");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){4 * HORIZ_ADVANCE_PX, 90}}
  };
  line.max_width_px = text_box_params.box.size.w;
  line.height_px = text_box_params.box.size.h;

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  // Foo
  pbl_test_assert(*word_iter_state.current.start == 'F');
  pbl_test_assert(*word_iter_state.current.end == ' ');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 3);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 3);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.origin.y == 0);
  pbl_test_assert(line.suffix_codepoint == 0);
  pbl_test_assert(*line.start == 'F');

  // b
  pbl_test_assert(*word_iter_state.current.start == 'b');
  pbl_test_assert(*word_iter_state.current.end == '\n');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 1);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 1);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == 0);
  pbl_test_assert(*line.start == 'b');

  // \n
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == '\n');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 0);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 0);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == 0);
  pbl_test_assert(*line.start == '\n');

  // \n
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == 'a');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 0);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 0);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == 0);
  pbl_test_assert(*line.start == '\n');

  // ar
  pbl_test_assert(*word_iter_state.current.start == 'a');
  pbl_test_assert(*word_iter_state.current.end == ' ');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 2);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 3);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == 0);
  pbl_test_assert(*line.start == 'a');

  // ani-
  pbl_test_assert(*word_iter_state.current.start == 'a');
  pbl_test_assert(*word_iter_state.current.end == '\0');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 11);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 4);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == '-');
  pbl_test_assert(*line.start == 'a');

  // mal-
  pbl_test_assert(*word_iter_state.current.start == 'm');
  pbl_test_assert(*word_iter_state.current.end == '\0');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 8);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 4);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == '-');
  pbl_test_assert(*line.start == 'm');

  // sty-
  pbl_test_assert(*word_iter_state.current.start == 's');
  pbl_test_assert(*word_iter_state.current.end == '\0');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 5);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 4);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == '-');
  pbl_test_assert(*line.start == 's');

  // le
  pbl_test_assert(*word_iter_state.current.start == 'l');
  pbl_test_assert(*word_iter_state.current.end == '\0');
  pbl_test_assert(word_iter_state.current.width_px == HORIZ_ADVANCE_PX * 2);

  line_reset(&line, utf8_bounds.start);
  pbl_test_assert(false == line_add_words(&line, &word_iter, nullptr));
  pbl_test_assert(line.height_px == 10);
  pbl_test_assert(line.width_px == HORIZ_ADVANCE_PX * 2);
  pbl_test_assert(line.origin.x == 0);
  pbl_test_assert(line.suffix_codepoint == 0);
  pbl_test_assert(*line.start == 'l');
}

PBL_TEST(line_layout, test_walk_lines_down) {
  // Allocate mutable types
  Iterator line_iter = ITERATOR_EMPTY;
  LineIterState line_iter_state = {};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "\n\n\0");
  pbl_test_assert(success);

  s_ctx.text_draw_state.text_box = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .box = (GRect){GPointZero, (GSize){7 * HORIZ_ADVANCE_PX, 80}}
  };
  s_ctx.text_draw_state.line = (Line){
    .max_width_px = s_ctx.text_draw_state.text_box.box.size.w,
    .height_px = s_ctx.text_draw_state.text_box.box.size.h,
    .start = utf8_bounds.start
  };

  // Init mutable types
  line_iter_init(&line_iter, &line_iter_state, &s_ctx.gcontext);

  // Tests
  int count = 0;
  while (true) {
    bool is_text_remaining =
        line_add_words(&s_ctx.text_draw_state.line, &line_iter_state.word_iter, nullptr);
    count++;
    if (!is_text_remaining) {
      // Exit after 2 lines
      pbl_test_assert(count == 2);
      break;
    }
    if (!iter_next(&line_iter)) {
      // Should not get here
      pbl_test_assert(false);
      break;
    }
  }
}
