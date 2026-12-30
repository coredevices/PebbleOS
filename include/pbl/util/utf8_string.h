/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/util/iterator.h>

/**
 * @defgroup util_utf8_string UTF-8 strings
 * @ingroup util
 * @brief Walking, validating, encoding and truncating UTF-8 strings.
 * @{
 */

/** Horizontal ellipsis (U+2026), UTF-8 encoded. */
#define PBL_UTF8_ELLIPSIS "\xe2\x80\xa6"

/** Range of a valid UTF-8 string. */
struct pbl_utf8_bounds {
  /** First byte of the string. */
  uint8_t *start;
  /** Terminating NUL of the string. */
  uint8_t *end;
};

/** State of a UTF-8 iterator. */
struct pbl_utf8_iter_state {
  /** Bounds being iterated. */
  const struct pbl_utf8_bounds *bounds;
  /** Start of the current code point, within the bounds. */
  uint8_t *current;
  /** Start of the next code point. */
  uint8_t *next;
  /** Current code point, 0 when there is none. */
  uint32_t codepoint;
};

/**
 * @brief Code point callback of pbl_utf8_each_codepoint().
 *
 * @param index Index of the code point in the string.
 * @param codepoint Code point.
 * @param context User context.
 * @return true to continue, false to stop.
 */
typedef bool (*pbl_utf8_codepoint_cb_t)(int index, uint32_t codepoint, void *context);

/**
 * @brief Check whether a NUL-terminated string is valid UTF-8.
 *
 * @param string String.
 * @return true if valid.
 */
bool pbl_utf8_is_valid_string(const char *string);

/**
 * @brief Get the start of the code point after the one at @p start.
 *
 * @param start Start of a code point.
 * @return Start of the next code point, NULL if none can be decoded.
 */
uint8_t *pbl_utf8_get_next(uint8_t *start);

/**
 * @brief Get the start of the code point before @p current.
 *
 * The string is assumed to be valid UTF-8.
 *
 * @param start Start of the string.
 * @param current Start of a code point.
 * @return Start of the previous code point, NULL at the start of the string.
 */
uint8_t *pbl_utf8_get_previous(uint8_t *start, uint8_t *current);

/**
 * @brief Decode the code point at @p string.
 *
 * @param string Start of a code point.
 * @param[out] next_ptr Start of the next code point, NULL if none. May be NULL.
 * @return Code point, 0 if none can be decoded.
 */
uint32_t pbl_utf8_peek_codepoint(uint8_t *string, uint8_t **next_ptr);

/**
 * @brief Copy the code point at @p origin.
 *
 * Nothing is copied if the code point is invalid or does not fit.
 *
 * @param dest Destination.
 * @param origin Start of a code point.
 * @param length Size of @p dest in bytes.
 * @return Number of bytes copied.
 */
size_t pbl_utf8_copy_character(uint8_t *dest, uint8_t *origin, size_t length);

/**
 * @brief Encode a code point.
 *
 * @param codepoint Code point.
 * @param dest Destination, at least 4 bytes.
 * @return Number of bytes written (1-4), 0 if the code point is invalid.
 */
size_t pbl_utf8_encode_codepoint(uint32_t codepoint, uint8_t *dest);

/**
 * @brief Get the length of a string cut to fit a buffer.
 *
 * A string that does not fit in @p max_size bytes, NUL included, is cut at the start of its last
 * code point that would not.
 *
 * @param text String.
 * @param max_size Buffer size in bytes, NUL included.
 * @return Length in bytes, less than @p max_size.
 */
size_t pbl_utf8_get_size_truncate(const char *text, size_t max_size);

/**
 * @brief Copy a string, ending it with an ellipsis when it does not fit.
 *
 * @param in_string String.
 * @param[out] out_buffer Destination, at least @p max_length bytes.
 * @param max_length Size of @p out_buffer in bytes, NUL included.
 * @return Size of the output in bytes, at most @p max_length.
 */
size_t pbl_utf8_truncate_with_ellipsis(const char *in_string, char *out_buffer, size_t max_length);

/**
 * @brief Get the bounds of a string.
 *
 * @param[out] success Whether the string is valid UTF-8.
 * @param text String.
 * @return Bounds, empty if the string is not valid.
 */
struct pbl_utf8_bounds pbl_utf8_get_bounds(bool *success, const char *text);

/**
 * @brief Initialize an iterator over a string.
 *
 * @param utf8_iter Iterator.
 * @param utf8_iter_state Iterator state.
 * @param bounds Bounds of the string.
 * @param start Code point to start at, within @p bounds.
 */
void pbl_utf8_iter_init(Iterator *utf8_iter, struct pbl_utf8_iter_state *utf8_iter_state,
                        const struct pbl_utf8_bounds *bounds, uint8_t *start);

/**
 * @brief Move an iterator to the next code point.
 *
 * @param state Iterator state.
 * @return false at the end of the string.
 */
bool pbl_utf8_iter_next(IteratorState state);

/**
 * @brief Move an iterator to the previous code point.
 *
 * @param state Iterator state.
 * @return false at the start of the string.
 */
bool pbl_utf8_iter_prev(IteratorState state);

/**
 * @brief Call @p callback for each code point of a string.
 *
 * @param str String.
 * @param callback Callback.
 * @param context User context.
 * @return false if the string is not valid UTF-8.
 */
bool pbl_utf8_each_codepoint(const char *str, pbl_utf8_codepoint_cb_t callback, void *context);

/** @} */
