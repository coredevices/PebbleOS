/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/iterator.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics_context.h>
#include <pebble/applib/graphics/text_layout_private.h>
#include <stubs_text_resources.h>

///////////////////////////////////////////////////////////
// Stubs

#include <stubs_app_state.h>

///////////////////////////////////////////////////////////
// Fakes

static GTextContext s_ctx;
static FrameBuffer s_fb;

size_t framebuffer_get_size_bytes(FrameBuffer *f) {
  return FRAMEBUFFER_SIZE_BYTES;
}

///////////////////////////////////////////////////////////
// Tests

PBL_TEST_SETUP(word_iterator) {
  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
}

PBL_TEST(word_iterator, test_string_empty) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(word_iter_state.current.start == word_iter_state.current.end);
  pbl_test_assert(!iter_next(&word_iter));
  pbl_test_assert(word_iter_state.current.width_px == 0);
}

PBL_TEST(word_iterator, test_unprintable) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, (char[]){0x10, 0x0});
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(word_iter_state.current.start == word_iter_state.current.end);
  pbl_test_assert(!iter_next(&word_iter));
  pbl_test_assert(word_iter_state.current.width_px == 0);
}

PBL_TEST(word_iterator, test_string_single_word) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "Animal\x02style");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(*word_iter_state.current.start == 'A');
  pbl_test_assert(*word_iter_state.current.end == '\0');
  pbl_test_assert(HORIZ_ADVANCE_PX * 11 == word_iter_state.current.width_px);
}

PBL_TEST(word_iterator, test_string_consecutive_newlines) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "In\n\n\nN\nout");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(*word_iter_state.current.start == 'I');
  pbl_test_assert(*word_iter_state.current.end == '\n');
  pbl_test_assert(HORIZ_ADVANCE_PX * 2 == word_iter_state.current.width_px);

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == '\n');
  pbl_test_assert(0 == word_iter_state.current.width_px);

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == '\n');

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == 'N');

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == 'N');
  pbl_test_assert(*word_iter_state.current.end == '\n');

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == 'o');

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == 'o');
  pbl_test_assert(*word_iter_state.current.end == '\0');

  pbl_test_assert(!iter_next(&word_iter));
}

PBL_TEST(word_iterator, test_em_space_word_break) {
  // EM SPACE (U+2003, UTF-8: \xe2\x80\x83) should act as a word break,
  // so the first word is "AB" (not "AB<em space>CD").
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};
  FontInfo font_info = {.max_height = 10};

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success,
                                                                 "AB\xe2\x80\x83"
                                                                 "CD");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .font = &font_info,
  };

  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // First word is "AB" — EM SPACE breaks the word
  pbl_test_assert(*word_iter_state.current.start == 'A');
  pbl_test_assert_eq(word_iter_state.current.width_px, 2 * HORIZ_ADVANCE_PX);
  // end points to the EM SPACE byte, not past "CD"
  pbl_test_assert((unsigned char)*word_iter_state.current.end == 0xe2);
}

PBL_TEST(word_iterator, test_no_break_space_no_word_break) {
  // NO-BREAK SPACE (U+00A0, UTF-8: \xc2\xa0) should NOT act as a word break
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};
  FontInfo font_info = {.max_height = 10};

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success,
                                                                 "AB\xc2\xa0"
                                                                 "CD");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
    .font = &font_info,
  };

  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Should be a single word (NO-BREAK SPACE doesn't break)
  pbl_test_assert(*word_iter_state.current.start == 'A');
  pbl_test_assert(!iter_next(&word_iter));
}

PBL_TEST(word_iterator, test_string_terminating_newlines) {
  // Allocate mutable types
  Iterator word_iter = (Iterator){};
  WordIterState word_iter_state = (WordIterState){};

  // Allocate immutable types
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "\nIn\nout\n");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  // Init mutable types
  word_iter_init(&word_iter, &word_iter_state, &s_ctx.gcontext, &text_box_params,
                 utf8_bounds.start);

  // Tests
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == 'I');
  pbl_test_assert(word_iter_state.current.width_px == 0);

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == 'I');
  pbl_test_assert(*word_iter_state.current.end == '\n');
  pbl_test_assert(HORIZ_ADVANCE_PX * 2 == word_iter_state.current.width_px);

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == 'o');

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == 'o');
  pbl_test_assert(*word_iter_state.current.end == '\n');

  pbl_test_assert(iter_next(&word_iter));
  pbl_test_assert(*word_iter_state.current.start == '\n');
  pbl_test_assert(*word_iter_state.current.end == '\0');

  pbl_test_assert(!iter_next(&word_iter));
}
