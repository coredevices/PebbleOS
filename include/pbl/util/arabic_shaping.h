/* SPDX-FileCopyrightText: 2026 Ahmed Hussein */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup util_arabic_shaping Arabic shaping
 * @ingroup util
 * @brief Contextual forms and Lam-Alef ligatures of Arabic letters.
 * @{
 */

/**
 * @brief Check whether a code point is a shapeable Arabic letter (U+0621-U+064A).
 *
 * Diacritics, numerals and other non-letters are not shapeable.
 *
 * @param cp Code point.
 * @return true if shapeable.
 */
bool pbl_arabic_is_shapeable(uint32_t cp);

/**
 * @brief Check whether a code point is a transparent Arabic combining mark (harakat etc.).
 *
 * These marks sit on a base letter and are skipped when picking the letters around another for
 * cursive joining.
 *
 * @param cp Code point.
 * @return true if transparent.
 */
bool pbl_arabic_is_transparent(uint32_t cp);

/**
 * @brief Shape a code point given its neighbours.
 *
 * Code points that are not shapeable Arabic letters are returned unchanged.
 *
 * @param prev_cp Previous code point, 0 at a string or segment boundary.
 * @param curr_cp Code point to shape.
 * @param next_cp Next code point, 0 at a string or segment boundary.
 * @return Contextual presentation form of @p curr_cp.
 */
uint32_t pbl_arabic_shape_codepoint(uint32_t prev_cp, uint32_t curr_cp, uint32_t next_cp);

/**
 * @brief Get the letter a contextual form belongs to.
 *
 * Code points that are not a contextual form of a single letter, Lam-Alef ligatures included, are
 * returned unchanged.
 *
 * @param cp Code point.
 * @return Base letter of @p cp.
 */
uint32_t pbl_arabic_base_codepoint(uint32_t cp);

/**
 * @brief Shape a code point, resolving a Lam-Alef ligature.
 *
 * When @p curr_cp is a Lam followed by an Alef variant in @p next_cp, the ligature is returned and
 * @p consumed_next is set so the caller skips @p next_cp. Otherwise it behaves like
 * pbl_arabic_shape_codepoint().
 *
 * @param prev_cp Previous code point, 0 at a string or segment boundary.
 * @param curr_cp Code point to shape.
 * @param next_cp Next code point, 0 at a string or segment boundary.
 * @param[out] consumed_next Whether @p next_cp is part of the returned glyph.
 * @return Shaped code point.
 */
uint32_t pbl_arabic_shape_pair(uint32_t prev_cp, uint32_t curr_cp, uint32_t next_cp,
                               bool *consumed_next);

/**
 * @brief Replace the Arabic letters of a string with their contextual forms.
 *
 * Shape before reversing right-to-left runs: the form of each letter depends on its neighbours.
 *
 * @param src UTF-8 string.
 * @param src_len Length of @p src in bytes.
 * @param[out] dest Shaped string.
 * @param dest_size Size of @p dest in bytes.
 * @return Number of bytes written, NUL excluded, 0 on failure.
 */
size_t pbl_arabic_shape_text(const uint8_t *src, size_t src_len, uint8_t *dest, size_t dest_size);

/** @} */
