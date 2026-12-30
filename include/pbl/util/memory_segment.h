/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

/**
 * @defgroup util_memory_segment Memory segments
 * @ingroup util
 * @brief Carving a contiguous chunk of memory into smaller, aligned chunks.
 * @{
 */

/** Contiguous chunk of memory. */
struct pbl_memory_segment {
  /** Lowest address of the segment. */
  void *start;
  /** One past the highest address of the segment. */
  void *end;
};

/**
 * @brief Get the size of the largest object a segment can hold.
 *
 * @param segment Segment.
 * @return Size in bytes.
 */
size_t pbl_memory_segment_get_size(struct pbl_memory_segment *segment);

/**
 * @brief Align the start of a segment for any object.
 *
 * @param segment Segment.
 */
void pbl_memory_segment_align(struct pbl_memory_segment *segment);

/**
 * @brief Split a segment in two.
 *
 * The child is taken from the start of the parent, and the start of the parent moves to the end
 * of the child. Both starts are then aligned for any object.
 *
 * @param parent Segment to split.
 * @param[out] child Segment taken from the parent. May be NULL.
 * @param size Size of the child in bytes.
 * @return Start of the child, NULL if the parent has no room for it.
 */
void *pbl_memory_segment_split(struct pbl_memory_segment *restrict parent,
                               struct pbl_memory_segment *restrict child, size_t size);

/** @} */
