/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "favorites.h"

#include <string.h>

#include <pbl_test.h>

PBL_TEST(call_favorites, order_and_deduplicate) {
  CallFavorites list = {};
  const char *formatted = "+1 (415) 555-0100";
  call_favorites_add(&list, "John", 4, formatted, strlen(formatted), 4);
  call_favorites_add(&list, "Sam", 3, "5550101", 7, 1);
  call_favorites_add(&list, "John", 4, "+14155550100", 12, 5);
  pbl_test_assert_eq(list.count, 2);
  pbl_test_assert_str_eq(list.items[0].name, "Sam");
  pbl_test_assert_str_eq(list.items[1].number, "+14155550100");
}

PBL_TEST(call_favorites, never_dial_partial_or_non_phone_addresses) {
  CallFavorites list = {};
  const char *invalid[] = {
    "",
    "+",
    "++1",
    "12+34",
    "555;123",
    "555 ext 2",
    "name@example.com",
    "*123#",
    "+1234567890123456",
    "1234567890123456"
  };
  for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
    call_favorites_add(&list, "", 0, invalid[i], strlen(invalid[i]), 0);
  }
  call_favorites_add(&list, "", 0,
                     "123\0"
                     "456",
                     7, 0);
  pbl_test_assert_eq(list.count, 0);
  pbl_test_assert(call_number_valid("+123456789012345"));
}

static void prv_load_page(CallFavorites *list) {
  for (int i = 0; i < 45; i++) {
    char number[] = {'5', '5', '5', '0' + i / 10, '0' + i % 10};
    call_favorites_add(list, "", 0, number, sizeof(number), 0);
    if (i == 19 || i == 39) {
      // The first record on the next page repeats the very first contact.
      call_favorites_add(list, "Duplicate", 9, "55-500", 6, 0);
    }
  }
}

PBL_TEST(call_favorites, page_forward_and_back_with_equal_order) {
  CallFavorites list = {};
  prv_load_page(&list);
  pbl_test_assert(list.more);
  pbl_test_assert_eq(list.count, 20);
  pbl_test_assert_str_eq(list.items[19].number, "55519");
  list = (CallFavorites){.cursor = list.items[19].rank};
  prv_load_page(&list);
  pbl_test_assert(list.more);
  pbl_test_assert_str_eq(list.items[0].number, "55520");
  list = (CallFavorites){.cursor = list.items[19].rank};
  prv_load_page(&list);
  pbl_test_assert(!list.more);
  pbl_test_assert_eq(list.count, 5);
  pbl_test_assert_str_eq(list.items[4].number, "55544");
  list = (CallFavorites){.backwards = true, .cursor = list.items[0].rank};
  prv_load_page(&list);
  pbl_test_assert(list.more);
  pbl_test_assert_str_eq(list.items[0].number, "55520");
  pbl_test_assert_str_eq(list.items[19].number, "55539");
  list = (CallFavorites){.backwards = true, .cursor = list.items[0].rank};
  prv_load_page(&list);
  pbl_test_assert(!list.more);
  pbl_test_assert_str_eq(list.items[0].number, "55500");
}
