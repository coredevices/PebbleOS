
/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/util/assert.h>
#include <pbl/util/iterator.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/utf8.h>
#include <pbl/util/utf8_string.h>

uint32_t pbl_utf8_peek_codepoint(uint8_t *stream, uint8_t **next_ptr) {
  uint32_t codepoint = 0;
  uint8_t state = 0;

  if (stream == nullptr) {
    return 0;
  }

  for (; *stream; stream++) {
    if (pbl_utf8_decode(&state, &codepoint, *stream)) {
      // not done, loop again
      continue;
    }
    if (next_ptr) {
      *next_ptr = ++stream;
    }
    return codepoint;
  }

  if (next_ptr) {
    *next_ptr = nullptr;
  }

  return 0;
}

uint8_t *pbl_utf8_get_next(uint8_t *stream) {
  uint32_t codepoint = 0;
  uint8_t state = 0;

  if (stream == nullptr) {
    return stream;
  }

  for (; *stream; stream++) {
    if (!pbl_utf8_decode(&state, &codepoint, *stream)) {
      // Valid codepoint found; advance to start of next code point
      return ++stream;
    }
  }

  // No valid codepoint found
  return nullptr;
}

// see http://stackoverflow.com/questions/22257486/iterate-backwards-through-a-utf8-multibyte-string
uint8_t *pbl_utf8_get_previous(uint8_t *start, uint8_t *stream) {
  do {
    if (stream <= start) {
      return nullptr;
    }
    --stream;
  } while ((*stream & 0xc0) == 0x80);

  return stream;
}

static uint8_t *prv_get_end(const char *text) {
  if (text == nullptr) {
    return (uint8_t *)text;
  }

  uint8_t *stream = (uint8_t *)text;
  uint32_t codepoint = 0;
  uint8_t state = 0;

  while (*stream) {
    pbl_utf8_decode(&state, &codepoint, *stream);
    stream++;
  }

  bool success = (state == PBL_UTF8_ACCEPT);
  if (!success) {
    return nullptr;
  }

  return (uint8_t *)stream;
}

bool pbl_utf8_is_valid_string(const char *char_stream) {
  return (prv_get_end(char_stream) != nullptr);
}

struct pbl_utf8_bounds pbl_utf8_get_bounds(bool *const success, char const *text) {
  struct pbl_utf8_bounds bounds;
  bounds.start = (uint8_t *)text;
  bounds.end = bounds.start;

  uint8_t *end = prv_get_end(text);

  if (nullptr == end) {
    *success = false;
    return bounds;
  }

  bounds.end = end;
  *success = true;
  return bounds;
}

bool pbl_utf8_iter_next(IteratorState state) {
  struct pbl_utf8_iter_state *utf8_iter_state = (struct pbl_utf8_iter_state *)state;
  PBL_UTIL_ASSERT(utf8_iter_state);

  utf8_iter_state->codepoint = 0; // Invalidate the cached codepoint

  if (utf8_iter_state->current >= utf8_iter_state->bounds->end) {
    return false;
  }

  utf8_iter_state->current = utf8_iter_state->next;

  if (utf8_iter_state->current == nullptr) {
    return false;
  }

  if (*utf8_iter_state->current == '\0') {
    return false;
  }

  utf8_iter_state->codepoint =
      pbl_utf8_peek_codepoint(utf8_iter_state->current, &utf8_iter_state->next);
  return true;
}

bool pbl_utf8_iter_prev(IteratorState state) {
  struct pbl_utf8_iter_state *utf8_iter_state = (struct pbl_utf8_iter_state *)state;
  PBL_UTIL_ASSERT(utf8_iter_state);

  utf8_iter_state->codepoint = 0;

  if (utf8_iter_state->current <= utf8_iter_state->bounds->start) {
    return false;
  }

  utf8_iter_state->current =
      pbl_utf8_get_previous(utf8_iter_state->bounds->start, utf8_iter_state->current);
  utf8_iter_state->codepoint =
      pbl_utf8_peek_codepoint(utf8_iter_state->current, &utf8_iter_state->next);
  return true;
}

void pbl_utf8_iter_init(Iterator *utf8_iter, struct pbl_utf8_iter_state *utf8_iter_state,
                        struct pbl_utf8_bounds const *bounds, uint8_t *start) {
  PBL_UTIL_ASSERT(utf8_iter_state);
  PBL_UTIL_ASSERT(bounds);

  utf8_iter_state->bounds = bounds;
  PBL_UTIL_ASSERT(start >= bounds->start);
  PBL_UTIL_ASSERT(start <= bounds->end);
  utf8_iter_state->current = start;
  utf8_iter_state->codepoint = pbl_utf8_peek_codepoint(start, &utf8_iter_state->next);

  iter_init(utf8_iter, (IteratorCallback)pbl_utf8_iter_next, pbl_utf8_iter_prev,
            (IteratorState)utf8_iter_state);
}

size_t pbl_utf8_encode_codepoint(uint32_t codepoint, uint8_t *dest) {
  if (codepoint < 0x80) {
    dest[0] = (uint8_t)codepoint;
    return 1;
  } else if (codepoint < 0x800) {
    dest[0] = (uint8_t)(0xC0 | (codepoint >> 6));
    dest[1] = (uint8_t)(0x80 | (codepoint & 0x3F));
    return 2;
  } else if (codepoint < 0x10000) {
    dest[0] = (uint8_t)(0xE0 | (codepoint >> 12));
    dest[1] = (uint8_t)(0x80 | ((codepoint >> 6) & 0x3F));
    dest[2] = (uint8_t)(0x80 | (codepoint & 0x3F));
    return 3;
  } else if (codepoint <= 0x10FFFF) {
    dest[0] = (uint8_t)(0xF0 | (codepoint >> 18));
    dest[1] = (uint8_t)(0x80 | ((codepoint >> 12) & 0x3F));
    dest[2] = (uint8_t)(0x80 | ((codepoint >> 6) & 0x3F));
    dest[3] = (uint8_t)(0x80 | (codepoint & 0x3F));
    return 4;
  }
  return 0; // Invalid codepoint
}

size_t pbl_utf8_copy_character(uint8_t *dest, uint8_t *origin, size_t length) {
  uint8_t *next_char = pbl_utf8_get_next(origin);
  // If next_char is NULL, we were asked to copy the last character, so just take the end of the
  // string.
  if (next_char == nullptr) {
    next_char = prv_get_end((char *)origin);
    // If we can't get the end, bail out.
    if (next_char == nullptr) {
      return 0;
    }
  }
  size_t len = next_char - origin;
  // Never copy a partial character; if it won't fit, do nothing.
  if (len > length) {
    return 0;
  }
  memcpy(dest, origin, len);
  return len;
}

size_t pbl_utf8_get_size_truncate(const char *text, size_t max_size) {
  PBL_UTIL_ASSERT(text);
  PBL_UTIL_ASSERT(max_size > 0);

  size_t len = strnlen(text, max_size);
  if (len == 0) {
    return len;
  }

  // get the start of the previous character if the string is too long
  if (max_size == len) {
    // src[len] is be valid because strnlen indicated that the source string is at least len
    // characters, therefore len can, at worst, only be the end of the string
    uint8_t *end = pbl_utf8_get_previous((uint8_t *)text, (uint8_t *)&text[len]);
    len = end - (uint8_t *)text;
  }

  return len;
}

size_t pbl_utf8_truncate_with_ellipsis(const char *in_string, char *out_buffer, size_t max_length) {
  const char ellipsis[] = PBL_UTF8_ELLIPSIS;
  const size_t ellipsis_length = PBL_ARRAY_SIZE(ellipsis);
  if (max_length < ellipsis_length) {
    return 0;
  }
  const size_t in_length_bytes = strlen(in_string) + 1;
  const size_t clamped_in_length_bytes =
      PBL_MIN(in_length_bytes, max_length - (ellipsis_length - 1));
  if (in_length_bytes > max_length) {
    // finds where the ellipsis should start, by asking pbl_utf8_get_size_truncate
    const size_t ellipsis_start_offset =
        pbl_utf8_get_size_truncate(in_string, clamped_in_length_bytes);
    strncpy(out_buffer, in_string, ellipsis_start_offset);
    strncpy(&out_buffer[ellipsis_start_offset], ellipsis, ellipsis_length);
    return ellipsis_start_offset + ellipsis_length;
  } else {
    strncpy(out_buffer, in_string, in_length_bytes);
  }
  return in_length_bytes;
}

bool pbl_utf8_each_codepoint(const char *str, pbl_utf8_codepoint_cb_t callback, void *context) {
  Iterator utf8_iter;
  struct pbl_utf8_iter_state utf8_iter_state;

  bool success = false;
  const struct pbl_utf8_bounds utf8_bounds = pbl_utf8_get_bounds(&success, str);
  if (!success) {
    return false;
  }

  pbl_utf8_iter_init(&utf8_iter, &utf8_iter_state, &utf8_bounds, utf8_bounds.start);

  int i = 0;
  while (utf8_iter_state.codepoint && callback(i++, utf8_iter_state.codepoint, context) &&
         iter_next(&utf8_iter)) {
  }
  return true;
}
