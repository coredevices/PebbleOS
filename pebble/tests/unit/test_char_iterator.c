/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <pbl/util/iterator.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics_context.h>
#include <pebble/applib/graphics/text_layout_private.h>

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

PBL_TEST_SETUP(char_iterator) {
  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
}

PBL_TEST(char_iterator, test_string_empty) {
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  Iterator char_iter;
  CharIterState char_iter_state;
  char_iter_init(&char_iter, &char_iter_state, &text_box_params, utf8_bounds.start);
  struct pbl_utf8_iter_state *utf8_iter_state =
      (struct pbl_utf8_iter_state *)&char_iter_state.utf8_iter_state;

  pbl_test_assert(utf8_iter_state->codepoint == 0);
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
}

PBL_TEST(char_iterator, decode_test_string_length_one) {
  Iterator char_iter;
  CharIterState char_iter_state;
  struct pbl_utf8_iter_state *utf8_iter_state =
      (struct pbl_utf8_iter_state *)&char_iter_state.utf8_iter_state;

  // Single-byte/ASCII
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds_single_byte = pbl_utf8_get_bounds(&success, "A");
  pbl_test_assert(success);

  const TextBoxParams text_box_params_single_byte = (TextBoxParams){
    .utf8_bounds = &utf8_bounds_single_byte,
  };

  char_iter_init(&char_iter, &char_iter_state, &text_box_params_single_byte,
                 utf8_bounds_single_byte.start);

  pbl_test_assert(utf8_iter_state->codepoint == 'A');
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));

  // Multi-byte char
  success = false;
  const struct pbl_utf8_bounds utf8_bounds_multi_byte = pbl_utf8_get_bounds(&success, "\xc3\xb0");
  pbl_test_assert(success);

  const TextBoxParams text_box_params_multi_byte = (TextBoxParams){
    .utf8_bounds = &utf8_bounds_multi_byte,
  };

  char_iter_init(&char_iter, &char_iter_state, &text_box_params_multi_byte,
                 utf8_bounds_multi_byte.start);

  pbl_test_assert(utf8_iter_state->codepoint == 0xf0);
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
}

PBL_TEST(char_iterator, decode_test_string_with_formatting_char) {
  Iterator char_iter;
  CharIterState char_iter_state;
  struct pbl_utf8_iter_state *utf8_iter_state =
      (struct pbl_utf8_iter_state *)&char_iter_state.utf8_iter_state;

  // Skip over codepoints that aren't newline and < 0x20
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, "A\nB\x01\x02");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  char_iter_init(&char_iter, &char_iter_state, &text_box_params, utf8_bounds.start);

  pbl_test_assert(utf8_iter_state->codepoint == 'A');
  pbl_test_assert(iter_next(&char_iter));
  pbl_test_assert(utf8_iter_state->codepoint == '\n');
  pbl_test_assert(iter_next(&char_iter));
  pbl_test_assert(utf8_iter_state->codepoint == 'B');
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
}

PBL_TEST(char_iterator, decode_test_string_with_initial_formatting_char) {
  Iterator char_iter;
  CharIterState char_iter_state;
  struct pbl_utf8_iter_state *utf8_iter_state =
      (struct pbl_utf8_iter_state *)&char_iter_state.utf8_iter_state;

  // Skip over codepoints that aren't newline and < 0x20
  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds =
      pbl_utf8_get_bounds(&success, "\x02\x11\x41\nB\x01 \x02");
  pbl_test_assert(success);

  const TextBoxParams text_box_params = (TextBoxParams){
    .utf8_bounds = &utf8_bounds,
  };

  char_iter_init(&char_iter, &char_iter_state, &text_box_params, utf8_bounds.start);

  pbl_test_assert(utf8_iter_state->codepoint == 0x02);
  pbl_test_assert(iter_next(&char_iter));
  pbl_test_assert(utf8_iter_state->codepoint == 'A'); // 0x41
  pbl_test_assert(iter_next(&char_iter));
  pbl_test_assert(utf8_iter_state->codepoint == '\n');
  pbl_test_assert(iter_next(&char_iter));
  pbl_test_assert(utf8_iter_state->codepoint == 'B');
  pbl_test_assert(iter_next(&char_iter));
  pbl_test_assert(utf8_iter_state->codepoint == ' ');
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
  pbl_test_assert(!iter_next(&char_iter));
}
