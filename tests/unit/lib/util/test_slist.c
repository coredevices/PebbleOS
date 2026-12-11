/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/slist.h>

#include <pbl_test.h>

// Stubs
///////////////////////////////////////////////////////////
int g_pbl_log_level = 0;
void pbl_log(int level, const char *src_filename, int src_line_number, const char *fmt, ...) {
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(slist) {
}

PBL_TEST_TEARDOWN(slist) {
}

PBL_TEST(slist, insert_after) {
  SingleListNode *tail = nullptr;
  SingleListNode a = SINGLE_LIST_NODE_NULL, b = SINGLE_LIST_NODE_NULL;
  tail = slist_insert_after(tail, &a);
  pbl_test_assert(tail == &a);
  tail = slist_insert_after(&a, &b);
  pbl_test_assert(tail == &b);
  pbl_test_assert(a.next == &b);
  pbl_test_assert(b.next == nullptr);
}

PBL_TEST(slist, insert_after_middle) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &c;
  slist_insert_after(&a, &b);
  pbl_test_assert(a.next == &b);
  pbl_test_assert(b.next == &c);
  pbl_test_assert(c.next == nullptr);
}

PBL_TEST(slist, prepend) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  SingleListNode *head;
  head = slist_prepend(&c, &b);
  pbl_test_assert(head == &b);
  pbl_test_assert(b.next == &c);
  head = slist_prepend(&b, &a);
  pbl_test_assert(head == &a);
  pbl_test_assert(a.next == &b);
  pbl_test_assert(b.next == &c);
  pbl_test_assert(c.next == nullptr);
}

PBL_TEST(slist, prepend_null) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode *head = slist_prepend(nullptr, &a);
  pbl_test_assert(head == &a);
  pbl_test_assert(a.next == nullptr);
}

PBL_TEST(slist, append) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  SingleListNode *tail;
  tail = slist_append(&a, &b);
  pbl_test_assert(tail == &b);
  tail = slist_append(&a, &c);
  pbl_test_assert(tail == &c);
  pbl_test_assert(a.next == &b);
  pbl_test_assert(b.next == &c);
  pbl_test_assert(c.next == nullptr);
}

PBL_TEST(slist, append_null) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode *tail = slist_append(nullptr, &a);
  pbl_test_assert(tail == &a);
}

PBL_TEST(slist, pop_head) {
  SingleListNode a = SINGLE_LIST_NODE_NULL, b = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  SingleListNode *new_head = slist_pop_head(&a);
  pbl_test_assert(new_head == &b);
  pbl_test_assert(a.next == nullptr);
  pbl_test_assert(b.next == nullptr);
}

PBL_TEST(slist, pop_head_single) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode *new_head = slist_pop_head(&a);
  pbl_test_assert(new_head == nullptr);
}

PBL_TEST(slist, pop_head_null) {
  pbl_test_assert(slist_pop_head(nullptr) == nullptr);
}

PBL_TEST(slist, remove_head) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  SingleListNode *head = &a;
  slist_remove(&a, &head);
  pbl_test_assert(head == &b);
  pbl_test_assert(a.next == nullptr);
  pbl_test_assert(b.next == &c);
}

PBL_TEST(slist, remove_middle) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  SingleListNode *head = &a;
  slist_remove(&b, &head);
  pbl_test_assert(head == &a);
  pbl_test_assert(a.next == &c);
  pbl_test_assert(b.next == nullptr);
  pbl_test_assert(c.next == nullptr);
}

PBL_TEST(slist, remove_tail) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  SingleListNode *head = &a;
  slist_remove(&c, &head);
  pbl_test_assert(head == &a);
  pbl_test_assert(a.next == &b);
  pbl_test_assert(b.next == nullptr);
  pbl_test_assert(c.next == nullptr);
}

PBL_TEST(slist, remove_only) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode *head = &a;
  slist_remove(&a, &head);
  pbl_test_assert(head == nullptr);
  pbl_test_assert(a.next == nullptr);
}

PBL_TEST(slist, remove_not_found) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode orphan = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  SingleListNode *head = &a;
  slist_remove(&orphan, &head);
  // List should be unchanged
  pbl_test_assert(head == &a);
  pbl_test_assert(a.next == &b);
  pbl_test_assert(b.next == nullptr);
}

PBL_TEST(slist, get_next) {
  SingleListNode a = SINGLE_LIST_NODE_NULL, b = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  pbl_test_assert(slist_get_next(&a) == &b);
  pbl_test_assert(slist_get_next(&b) == nullptr);
  pbl_test_assert(slist_get_next(nullptr) == nullptr);
}

PBL_TEST(slist, get_tail) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  pbl_test_assert(slist_get_tail(&a) == &c);
  pbl_test_assert(slist_get_tail(&b) == &c);
  pbl_test_assert(slist_get_tail(&c) == &c);
  pbl_test_assert(slist_get_tail(nullptr) == nullptr);
}

PBL_TEST(slist, is_tail) {
  SingleListNode a = SINGLE_LIST_NODE_NULL, b = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  pbl_test_assert(!slist_is_tail(&a));
  pbl_test_assert(slist_is_tail(&b));
  pbl_test_assert(!slist_is_tail(nullptr));
}

PBL_TEST(slist, count) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  pbl_test_assert_eq(slist_count(&a), 3);
  pbl_test_assert_eq(slist_count(&b), 2);
  pbl_test_assert_eq(slist_count(&c), 1);
  pbl_test_assert_eq(slist_count(nullptr), 0);
}

PBL_TEST(slist, contains) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  SingleListNode orphan = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  pbl_test_assert(slist_contains(&a, &a));
  pbl_test_assert(slist_contains(&a, &b));
  pbl_test_assert(slist_contains(&a, &c));
  pbl_test_assert(!slist_contains(&a, &orphan));
  pbl_test_assert(!slist_contains(nullptr, &a));
  pbl_test_assert(!slist_contains(&a, nullptr));
}

typedef struct SIntNode {
  SingleListNode list_node;
  int value;
} SIntNode;

static bool prv_filter_value(SingleListNode *node, void *data) {
  SIntNode *int_node = (SIntNode *)node;
  return int_node->value == (int)(intptr_t)data;
}

PBL_TEST(slist, find) {
  SIntNode a = {.value = 10};
  SIntNode b = {.value = 20};
  SIntNode c = {.value = 30};
  slist_init(&a.list_node);
  slist_init(&b.list_node);
  slist_init(&c.list_node);
  a.list_node.next = &b.list_node;
  b.list_node.next = &c.list_node;

  pbl_test_assert(slist_find(&a.list_node, prv_filter_value, (void *)(intptr_t)20) == &b.list_node);
  pbl_test_assert(slist_find(&a.list_node, prv_filter_value, (void *)(intptr_t)30) == &c.list_node);
  pbl_test_assert(slist_find(&a.list_node, prv_filter_value, (void *)(intptr_t)10) == &a.list_node);
  pbl_test_assert(slist_find(&a.list_node, prv_filter_value, (void *)(intptr_t)99) == nullptr);
  pbl_test_assert(slist_find(nullptr, prv_filter_value, (void *)(intptr_t)10) == nullptr);
}

static int prv_sort_comparator(SIntNode *a, SIntNode *b) {
  return b->value - a->value;
}

PBL_TEST(slist, sort_ascending) {
  SIntNode bar1 = {.value = 1};
  SIntNode bar2 = {.value = 2};
  SIntNode bar3 = {.value = 3};
  slist_init(&bar1.list_node);
  slist_init(&bar2.list_node);
  slist_init(&bar3.list_node);

  SingleListNode *head = nullptr;

  head = slist_sorted_add(head, &bar2.list_node, (Comparator)prv_sort_comparator, true);
  pbl_test_assert(head == &bar2.list_node);

  head = slist_sorted_add(head, &bar3.list_node, (Comparator)prv_sort_comparator, true);
  pbl_test_assert(head == &bar2.list_node);
  pbl_test_assert(slist_get_tail(head) == &bar3.list_node);

  head = slist_sorted_add(head, &bar1.list_node, (Comparator)prv_sort_comparator, true);
  pbl_test_assert(head == &bar1.list_node);
  pbl_test_assert(slist_get_next(head) == &bar2.list_node);
  pbl_test_assert(slist_get_tail(head) == &bar3.list_node);
}

PBL_TEST(slist, sort_descending) {
  SIntNode bar1 = {.value = 1};
  SIntNode bar2 = {.value = 2};
  SIntNode bar3 = {.value = 3};
  slist_init(&bar1.list_node);
  slist_init(&bar2.list_node);
  slist_init(&bar3.list_node);

  SingleListNode *head = nullptr;

  head = slist_sorted_add(head, &bar2.list_node, (Comparator)prv_sort_comparator, false);
  pbl_test_assert(head == &bar2.list_node);

  head = slist_sorted_add(head, &bar3.list_node, (Comparator)prv_sort_comparator, false);
  pbl_test_assert(head == &bar3.list_node);
  pbl_test_assert(slist_get_tail(head) == &bar2.list_node);

  head = slist_sorted_add(head, &bar1.list_node, (Comparator)prv_sort_comparator, false);
  pbl_test_assert(head == &bar3.list_node);
  pbl_test_assert(slist_get_next(head) == &bar2.list_node);
  pbl_test_assert(slist_get_tail(head) == &bar1.list_node);
}

PBL_TEST(slist, concatenate) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  SingleListNode d = SINGLE_LIST_NODE_NULL;
  SingleListNode e = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  d.next = &e;

  SingleListNode *head = slist_concatenate(&a, &d);
  pbl_test_assert(head == &a);
  pbl_test_assert(c.next == &d);
  pbl_test_assert(d.next == &e);
  pbl_test_assert(e.next == nullptr);
  pbl_test_assert_eq(slist_count(head), 5);
}

PBL_TEST(slist, concatenate_null) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  pbl_test_assert(slist_concatenate(nullptr, &a) == &a);
  pbl_test_assert(slist_concatenate(&a, nullptr) == &a);
  pbl_test_assert(slist_concatenate(nullptr, nullptr) == nullptr);
}

#define CTX_VALUE 0xdeadbeef
#define INT_VALUE 17

static bool prv_slist_set_val_each(SingleListNode *node, void *context) {
  SIntNode *int_node = (SIntNode *)node;
  int_node->value = INT_VALUE;
  pbl_test_assert_eq(CTX_VALUE, (uintptr_t)context);
  return true;
}

PBL_TEST(slist, each) {
  SIntNode a = {}, b = {}, c = {};
  SingleListNode *head;
  head = slist_prepend((SingleListNode *)&c, (SingleListNode *)&b);
  head = slist_prepend((SingleListNode *)&b, (SingleListNode *)&a);

  pbl_test_assert_eq(slist_count(head), 3);
  slist_foreach(head, prv_slist_set_val_each, (void *)(uintptr_t)CTX_VALUE);

  uint32_t num_nodes = 0;
  SingleListNode *temp = head;
  while (temp) {
    SingleListNode *next = temp->next;
    SIntNode *int_node = (SIntNode *)temp;
    pbl_test_assert_eq(int_node->value, INT_VALUE);
    temp = next;
    num_nodes++;
  }

  pbl_test_assert_eq(num_nodes, 3);
}

static bool prv_stop_at_second(SingleListNode *node, void *context) {
  int *count = (int *)context;
  (*count)++;
  return (*count < 2);
}

PBL_TEST(slist, each_early_stop) {
  SingleListNode a = SINGLE_LIST_NODE_NULL;
  SingleListNode b = SINGLE_LIST_NODE_NULL;
  SingleListNode c = SINGLE_LIST_NODE_NULL;
  a.next = &b;
  b.next = &c;
  int count = 0;
  slist_foreach(&a, prv_stop_at_second, &count);
  pbl_test_assert_eq(count, 2);
}
