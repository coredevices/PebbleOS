/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/list.h>

#include <pbl_test.h>

// Stubs
///////////////////////////////////////////////////////////
int g_pbl_log_level = 0;
void pbl_log(int level, const char *src_filename, int src_line_number, const char *fmt, ...) {
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(list) {
}

PBL_TEST_TEARDOWN(list) {
}

PBL_TEST(list, insert_after) {
  ListNode *tail = nullptr;
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL;
  tail = list_insert_after(tail, &a);
  pbl_test_assert(tail == &a);
  tail = list_insert_after(&a, &b);
  pbl_test_assert(tail == &b);
}

PBL_TEST(list, insert_before) {
  ListNode *head = nullptr;
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL;
  head = list_insert_before(head, &a);
  pbl_test_assert(head == &a);
  head = list_insert_before(&b, &a);
  pbl_test_assert(head == &a);
}

PBL_TEST(list, pop_head) {
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL;
  list_insert_after(&a, &b);
  ListNode *new_head = list_pop_head(&b);
  pbl_test_assert(new_head == &b);
  pbl_test_assert(list_get_next(&a) == nullptr);
  pbl_test_assert(list_get_head(&b) == &b);
}

PBL_TEST(list, pop_tail) {
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL;
  list_insert_after(&a, &b);
  ListNode *new_tail = list_pop_tail(&a);
  pbl_test_assert(new_tail == &a);
  pbl_test_assert(list_get_prev(&b) == nullptr);
  pbl_test_assert(list_get_tail(&b) == &b);
}

PBL_TEST(list, append) {
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL, c = LIST_NODE_NULL;
  ListNode *tail;
  tail = list_append(&a, &b);
  pbl_test_assert(tail == &b);
  tail = list_append(&a, &c);
  pbl_test_assert(tail == &c);
  pbl_test_assert(list_get_prev(&a) == nullptr);
  pbl_test_assert(list_get_next(&a) == &b);
  pbl_test_assert(list_get_prev(&b) == &a);
  pbl_test_assert(list_get_next(&b) == &c);
  pbl_test_assert(list_get_prev(&c) == &b);
  pbl_test_assert(list_get_next(&c) == nullptr);
}

PBL_TEST(list, prepend) {
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL, c = LIST_NODE_NULL;
  ListNode *head;
  head = list_prepend(&c, &b);
  pbl_test_assert(head == &b);
  head = list_prepend(&b, &a);
  pbl_test_assert(head == &a);
  pbl_test_assert(list_get_prev(&a) == nullptr);
  pbl_test_assert(list_get_next(&a) == &b);
  pbl_test_assert(list_get_prev(&b) == &a);
  pbl_test_assert(list_get_next(&b) == &c);
  pbl_test_assert(list_get_prev(&c) == &b);
  pbl_test_assert(list_get_next(&c) == nullptr);
}

PBL_TEST(list, count) {
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL, c = LIST_NODE_NULL;
  ListNode *tail = list_append(list_append(&a, &b), &c);
  pbl_test_assert(list_count(tail) == 3);
  pbl_test_assert(list_count(&a) == 3);
  pbl_test_assert(list_count(&b) == 3);
  pbl_test_assert(list_count(&c) == 3);
  pbl_test_assert(list_count_to_tail_from(&a) == 3);
  pbl_test_assert(list_count_to_tail_from(&b) == 2);
  pbl_test_assert(list_count_to_tail_from(&c) == 1);
  pbl_test_assert(list_count_to_head_from(&c) == 3);
  pbl_test_assert(list_count_to_head_from(&b) == 2);
  pbl_test_assert(list_count_to_head_from(&a) == 1);
}

typedef struct IntNode {
  ListNode list_node;
  int value;
} IntNode;

int sorting_comparator(IntNode *a, IntNode *b) {
  return b->value - a->value;
}

PBL_TEST(list, sort_ascending) {
  IntNode bar1 = {.value = 1};
  IntNode bar2 = {.value = 2};
  IntNode bar3 = {.value = 3};

  ListNode *head = 0;

  head = list_sorted_add(head, &bar2.list_node, (Comparator)sorting_comparator, true);
  pbl_test_assert(head == &bar2.list_node);

  head = list_sorted_add(head, &bar3.list_node, (Comparator)sorting_comparator, true);
  pbl_test_assert(head == &bar2.list_node);
  pbl_test_assert(list_get_tail(head) == &bar3.list_node);

  head = list_sorted_add(head, &bar1.list_node, (Comparator)sorting_comparator, true);
  pbl_test_assert(head == &bar1.list_node);
  pbl_test_assert(list_get_next(head) == &bar2.list_node);
  pbl_test_assert(list_get_tail(head) == &bar3.list_node);
}

PBL_TEST(list, sort_descending) {
  IntNode bar1 = {.value = 1};
  IntNode bar2 = {.value = 2};
  IntNode bar3 = {.value = 3};

  ListNode *head = 0;

  head = list_sorted_add(head, &bar2.list_node, (Comparator)sorting_comparator, false);
  pbl_test_assert(head == &bar2.list_node);

  head = list_sorted_add(head, &bar3.list_node, (Comparator)sorting_comparator, false);
  pbl_test_assert(head == &bar3.list_node);
  pbl_test_assert(list_get_tail(head) == &bar2.list_node);

  head = list_sorted_add(head, &bar1.list_node, (Comparator)sorting_comparator, false);
  pbl_test_assert(head == &bar3.list_node);
  pbl_test_assert(list_get_next(head) == &bar2.list_node);
  pbl_test_assert(list_get_tail(head) == &bar1.list_node);
}

static bool is_odd(IntNode *node, void *data) {
  return (node->value & 1);
  (void)data;
}

static bool is_even(IntNode *node, void *data) {
  return ((node->value & 1) == 0);
  (void)data;
}

PBL_TEST(list, find_next_and_prev) {
  IntNode bar[5] = {};
  ListNode *tail = nullptr;
  for (int i = 0; i < 5; ++i) {
    bar[i].value = i;
    tail = list_append(tail, &bar[i].list_node);
  }
  bool (*filter_odd)(ListNode *, void *) = (bool (*)(ListNode *, void *))is_odd;
  bool (*filter_even)(ListNode *, void *) = (bool (*)(ListNode *, void *))is_even;
  // Find next odd one after '2':
  pbl_test_assert(list_find_next(&bar[2].list_node, filter_odd, false, nullptr) ==
                  &bar[3].list_node);
  // 5 is the last odd number, so NULL is next:
  pbl_test_assert(list_find_next(&bar[4].list_node, filter_odd, false, nullptr) == nullptr);
  // Test wrap around, find '1' after '4':
  pbl_test_assert(list_find_next(&bar[4].list_node, filter_odd, true, nullptr) ==
                  &bar[1].list_node);
  // Test wrap around matching first item, find '0' after '4':
  pbl_test_assert(list_find_next(&bar[4].list_node, filter_even, true, nullptr) ==
                  &bar[0].list_node);
  // Find prev odd one before '2':
  pbl_test_assert(list_find_prev(&bar[2].list_node, filter_odd, false, nullptr) ==
                  &bar[1].list_node);
  // '1' is the first odd number, so NULL is prev:
  pbl_test_assert(list_find_prev(&bar[1].list_node, filter_odd, false, nullptr) == nullptr);
  // Test wrap around, find '3' before '0':
  pbl_test_assert(list_find_prev(&bar[0].list_node, filter_odd, true, nullptr) ==
                  &bar[3].list_node);
  // Test wrap around matching last item, find '4' before '0':
  pbl_test_assert(list_find_prev(&bar[0].list_node, filter_even, true, nullptr) ==
                  &bar[4].list_node);

  // Make everything even:
  for (int i = 0; i < 5; ++i) {
    bar[i].value = i * 2;
  }
  // Wrap around once, find nothing and return NULL:
  pbl_test_assert(list_find_next(&bar[3].list_node, (bool (*)(ListNode *, void *))is_odd, true,
                                 nullptr) == nullptr);
  pbl_test_assert(list_find_prev(&bar[3].list_node, (bool (*)(ListNode *, void *))is_odd, true,
                                 nullptr) == nullptr);

  // Test NULL starting node:
  pbl_test_assert(list_find_next(nullptr, filter_odd, false, nullptr) == nullptr);
  pbl_test_assert(list_find_prev(nullptr, filter_odd, false, nullptr) == nullptr);
}

PBL_TEST(list, concatenate) {
  ListNode a = LIST_NODE_NULL, b = LIST_NODE_NULL, c = LIST_NODE_NULL;
  ListNode d = LIST_NODE_NULL, e = LIST_NODE_NULL, f = LIST_NODE_NULL;

  pbl_test_assert_ptr_eq(list_concatenate(&a, &b), &a);
  pbl_test_assert_ptr_eq(a.next, &b);
  pbl_test_assert_ptr_eq(b.prev, &a);

  pbl_test_assert_ptr_eq(list_concatenate(&b, &c), &a);
  pbl_test_assert_ptr_eq(b.next, &c);
  pbl_test_assert_ptr_eq(c.prev, &b);

  pbl_test_assert_ptr_eq(list_concatenate(&e, &f), &e);
  pbl_test_assert_ptr_eq(list_concatenate(&d, &f), &d);

  pbl_test_assert_ptr_eq(list_concatenate(&f, &d), &d);
  pbl_test_assert_ptr_eq(list_concatenate(nullptr, &d), &d);
  pbl_test_assert_ptr_eq(list_concatenate(nullptr, &f), &d);
  pbl_test_assert_ptr_eq(list_concatenate(&f, nullptr), &d);
  pbl_test_assert_ptr_eq(list_concatenate(&d, nullptr), &d);

  pbl_test_assert_ptr_eq(list_concatenate(&a, &d), &a);
  pbl_test_assert_ptr_eq(list_get_head(&e), &a);
  pbl_test_assert_ptr_eq(list_get_tail(&b), &f);

  c.next = nullptr;
  d.prev = nullptr;

  pbl_test_assert_ptr_eq(list_concatenate(&c, &f), &a);
  pbl_test_assert_ptr_eq(list_get_head(&e), &a);
  pbl_test_assert_ptr_eq(list_get_tail(&b), &f);
}

#define CTX_VALUE 0xdeadbeef
#define INT_VALUE 17

static bool prv_list_set_val_each(ListNode *node, void *context) {
  IntNode *int_node = (IntNode *)node;
  int_node->value = INT_VALUE;
  pbl_test_assert_eq(CTX_VALUE, (uintptr_t)context);
  return true;
}

PBL_TEST(list, each) {
  IntNode a = {}, b = {}, c = {};
  ListNode *head;
  head = list_prepend((ListNode *)&c, (ListNode *)&b);
  head = list_prepend((ListNode *)&b, (ListNode *)&a);

  pbl_test_assert_eq(list_count((ListNode *)head), 3);
  list_foreach(head, prv_list_set_val_each, (void *)(uintptr_t)CTX_VALUE);

  uint32_t num_nodes = 0;
  ListNode *temp = head;
  while (temp) {
    ListNode *next = temp->next;
    IntNode *int_node = (IntNode *)temp;
    pbl_test_assert_eq(int_node->value, INT_VALUE);
    temp = next;
    num_nodes++;
  }

  pbl_test_assert_eq(num_nodes, 3);
}
