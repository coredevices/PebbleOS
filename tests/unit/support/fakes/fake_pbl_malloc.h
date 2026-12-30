/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/util/list.h>
#include <pbl/util/math.h>

#include <pbl_test.h>

typedef struct {
  ListNode list_node;
  size_t bytes;
  void *ptr;
  void *lr;
} PointerListNode;

static PointerListNode *s_pointer_list = nullptr;

static bool prv_pointer_list_filter(ListNode *node, void *ptr) {
  return ((PointerListNode *)node)->ptr == ptr;
}

static void prv_pointer_list_add(void *ptr, size_t bytes, void *lr) {
  PointerListNode *node = malloc(sizeof(PointerListNode));
  list_init(&node->list_node);
  node->ptr = ptr;
  node->bytes = bytes;
  node->lr = lr;
  s_pointer_list = (PointerListNode *)list_prepend((ListNode *)s_pointer_list, &node->list_node);
}

//! @return true iff ptr is currently a live tracked allocation. Useful for
//! safely deciding whether a pointer recovered from a union (where it may
//! overlap non-pointer data) is a real heap allocation that must be freed.
static inline bool fake_pbl_malloc_contains(void *ptr) {
  return list_find((ListNode *)s_pointer_list, prv_pointer_list_filter, ptr) != nullptr;
}

static void prv_pointer_list_remove(void *ptr) {
  ListNode *node = list_find((ListNode *)s_pointer_list, prv_pointer_list_filter, ptr);
  if (!node && ptr) {
    printf("*** INVALID FREE: %p\n", ptr);
    pbl_test_fail("Pointer has not been alloc'd (maybe a double free?)");
  }

  list_remove(node, (ListNode **)&s_pointer_list, nullptr);
  free(node);
}

static size_t s_max_size_allowed = ~0;

static void *malloc_and_track(size_t bytes, void *lr) {
  if (bytes >= s_max_size_allowed) {
    return nullptr;
  }
  void *rt = malloc(bytes);
  prv_pointer_list_add(rt, bytes, lr);
  return rt;
}

static void *calloc_and_track(int n, size_t bytes, void *lr) {
  if ((bytes * n) >= s_max_size_allowed) {
    return nullptr;
  }

  void *rt = calloc(n, bytes);
  prv_pointer_list_add(rt, bytes, lr);
  return rt;
}

void fake_malloc_set_largest_free_block(size_t bytes) {
  s_max_size_allowed = bytes;
}

static void free_and_track(void *ptr) {
  prv_pointer_list_remove(ptr);
  free(ptr);
}

void *realloc_and_track(void *ptr, size_t bytes, void *lr) {
  void *new_ptr = malloc_and_track(bytes, lr);
  if (new_ptr && ptr) {
    ListNode *node = list_find((ListNode *)s_pointer_list, prv_pointer_list_filter, ptr);
    pbl_test_assert(node);
    memcpy(new_ptr, ptr, PBL_MIN(((PointerListNode *)node)->bytes, bytes));
    free_and_track(ptr);
  }
  return new_ptr;
}

int fake_pbl_malloc_num_net_allocs(void) {
  return list_count((ListNode *)s_pointer_list);
}

void fake_pbl_malloc_check_net_allocs(void) {
  if (fake_pbl_malloc_num_net_allocs() > 0) {
    ListNode *node = (ListNode *)s_pointer_list;
    while (node) {
      PointerListNode *ptr_node = (PointerListNode *)node;
      printf("Still allocated: %p (%zu bytes, lr %p)\n", ptr_node->ptr, ptr_node->bytes,
             ptr_node->lr);
      node = list_get_next(node);
    }
  }
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
}

void fake_pbl_malloc_clear_tracking(void) {
  while (s_pointer_list) {
    ListNode *new_head = list_pop_head((ListNode *)s_pointer_list);
    free(s_pointer_list);
    s_pointer_list = (PointerListNode *)new_head;
  }
  s_max_size_allowed = ~0;
}

void *applib_zalloc(size_t bytes) {
  return calloc_and_track(1, bytes, PBL_RETURN_ADDRESS(0));
}

void applib_free(void *ptr) {
  free_and_track(ptr);
}

void *app_malloc(size_t bytes) {
  return malloc_and_track(bytes, PBL_RETURN_ADDRESS(0));
}

void *app_malloc_check(size_t bytes) {
  return malloc_and_track(bytes, PBL_RETURN_ADDRESS(0));
}

void app_free(void *ptr) {
  free_and_track(ptr);
}

static struct pbl_heap s_heap;
struct pbl_heap *pbl_malloc_heap(void) {
  return &s_heap;
}

void *pbl_malloc(size_t size) {
  return malloc_and_track(size, PBL_RETURN_ADDRESS(0));
}

void *pbl_malloc_check(size_t size) {
  return malloc_and_track(size, PBL_RETURN_ADDRESS(0));
}

void *pbl_zalloc(size_t size) {
  return calloc_and_track(1, size, PBL_RETURN_ADDRESS(0));
}

void *pbl_zalloc_check(size_t size) {
  return calloc_and_track(1, size, PBL_RETURN_ADDRESS(0));
}

void *pbl_calloc(size_t count, size_t size) {
  return calloc_and_track(count, size, PBL_RETURN_ADDRESS(0));
}

void *pbl_calloc_check(size_t count, size_t size) {
  return calloc_and_track(count, size, PBL_RETURN_ADDRESS(0));
}

void *pbl_realloc(void *ptr, size_t size) {
  return realloc_and_track(ptr, size, PBL_RETURN_ADDRESS(0));
}

char *pbl_strdup(const char *s) {
  char *r = malloc_and_track(strlen(s) + 1, PBL_RETURN_ADDRESS(0));
  if (r) {
    strcpy(r, s);
  }
  return r;
}

char *pbl_strdup_check(const char *s) {
  return pbl_strdup(s);
}

void pbl_free(void *ptr) {
  free_and_track(ptr);
}

void smart_free(void *ptr) {
  free_and_track(ptr);
}
