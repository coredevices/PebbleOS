/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <stdint.h>

#include <pbl/util/assert.h>
#include <pbl/util/memory_segment.h>

// Remove once the Bamboo build agents build unit tests with a more
// C11-compliant compiler (i.e. clang >= 3.5)
#if !defined(__CLANG_MAX_ALIGN_T_DEFINED) && !defined(_GCC_MAX_ALIGN_T)
typedef long double max_align_t;
#endif

static void prv_assert_sane_segment(struct pbl_memory_segment *segment) {
  PBL_UTIL_ASSERT(segment->start <= segment->end);
}

static void *prv_align(void *ptr) {
  uintptr_t c = (uintptr_t)ptr;
  // Advance the pointer to the next alignment boundary.
  return (void *)((c + alignof(max_align_t) - 1) & ~(alignof(max_align_t) - 1));
}

size_t pbl_memory_segment_get_size(struct pbl_memory_segment *segment) {
  prv_assert_sane_segment(segment);
  return (size_t)((uintptr_t)segment->end - (uintptr_t)segment->start);
}

void pbl_memory_segment_align(struct pbl_memory_segment *segment) {
  segment->start = prv_align(segment->start);
  prv_assert_sane_segment(segment);
}

void *pbl_memory_segment_split(struct pbl_memory_segment *restrict parent,
                               struct pbl_memory_segment *restrict child, size_t size) {
  prv_assert_sane_segment(parent);
  char *child_start = prv_align(parent->start);
  void *child_end = child_start + size;
  if (child_end > parent->end) {
    // Requested size is too big to fit in the parent segment.
    return nullptr;
  }
  void *adjusted_parent_start = prv_align(child_end);
  if (adjusted_parent_start > parent->end) {
    // The child has left no room for the adjusted parent.
    return nullptr;
  }
  parent->start = adjusted_parent_start;

  if (child) {
    *child = (struct pbl_memory_segment){
      .start = child_start,
      .end = child_end,
    };
  }
  return child_start;
}
