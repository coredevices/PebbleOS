/* SPDX-FileCopyrightText: 2026 Ahmed Hussein */
/* SPDX-FileCopyrightText: 2026 Khalid Nuaim (kaluaim) */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup util_bidi Bidirectional text
 * @ingroup util
 * @brief Minimal bidirectional text engine, a subset of Unicode UAX 9.
 *
 * Implements the rules that matter for a single line of text: P2/P3 (paragraph direction), W1
 * (marks follow their base), W2 and W4-W7 (numbers take their class from the letter before them
 * and absorb their separators and terminators), N1/N2 (neutrals take the surrounding direction,
 * otherwise the paragraph direction), I1/I2 (embedding levels 0-2) and L4 (mirrored glyphs). The
 * caller reorders runs by level (L2). Bracket pairs (N0), explicit directional controls, isolates
 * and levels above two are not implemented.
 * @{
 */

/**
 * @brief Check whether a UTF-8 range needs bidirectional processing at all.
 *
 * Scans raw bytes for every block the class table calls strong right-to-left, so pure-ASCII text
 * costs one comparison per byte.
 *
 * @param start Start of the range.
 * @param end End of the range (exclusive).
 * @return true if the range holds a right-to-left character.
 */
bool pbl_bidi_is_needed(const uint8_t *start, const uint8_t *end);

/**
 * @brief Resolve the paragraph direction of a UTF-8 range (UAX 9 P2/P3).
 *
 * The first strong character wins; ranges without one are left-to-right.
 *
 * @param start Start of the range.
 * @param end End of the range (exclusive).
 * @return true if the paragraph reads right-to-left.
 */
bool pbl_bidi_paragraph_is_rtl(const uint8_t *start, const uint8_t *end);

/**
 * @brief Find the extent of the directional run starting at @p pos.
 *
 * Weak types are folded into the neighbouring number and neutrals are resolved against the
 * surrounding runs, so the returned range is a maximal stretch at one embedding level. Levels
 * follow UAX 9 I1/I2 and stay within 0-2: even levels read left-to-right, odd levels
 * right-to-left.
 *
 * @param line_start Start of the line, used to look behind @p pos.
 * @param pos Start of the run, within the line.
 * @param end End of the line (exclusive).
 * @param para_is_rtl Paragraph direction, from pbl_bidi_paragraph_is_rtl().
 * @param[out] run_level Embedding level of the run.
 * @return First code point after the run, @p pos on failure.
 */
uint8_t *pbl_bidi_next_run(const uint8_t *line_start, uint8_t *pos, const uint8_t *end,
                           bool para_is_rtl, uint8_t *run_level);

/**
 * @brief Get the mirrored form of a code point (UAX 9 L4).
 *
 * Glyphs such as brackets are drawn mirrored inside a right-to-left run.
 *
 * @param cp Code point.
 * @return Mirrored code point, @p cp if it has no mirrored form.
 */
uint32_t pbl_bidi_mirror_codepoint(uint32_t cp);

/**
 * @brief Reverse the code points of a run for right-to-left display.
 *
 * Combining marks stay behind the base character they attach to.
 *
 * @param src UTF-8 run.
 * @param src_len Length of @p src in bytes.
 * @param[out] dest Reversed run.
 * @param dest_size Size of @p dest in bytes.
 * @return Number of bytes written, NUL excluded, 0 on failure.
 */
size_t pbl_bidi_reverse_run(const uint8_t *src, size_t src_len, uint8_t *dest, size_t dest_size);

/**
 * @brief Check whether a UTF-8 range holds a shapeable Arabic letter.
 *
 * @param start Start of the range.
 * @param end End of the range (exclusive).
 * @return true if the range holds a shapeable Arabic letter.
 */
bool pbl_bidi_contains_arabic(const uint8_t *start, const uint8_t *end);

/** @} */
