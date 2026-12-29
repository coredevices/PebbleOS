/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/util/string_list.h>

#include <pbl_test.h>

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(string_list) {
}

PBL_TEST_TEARDOWN(string_list) {
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(string_list, test) {
  struct pbl_string_list *list = malloc(20);
  memset(list, 0, 20);
  // no data
  list->serialized_byte_length = 0;
  pbl_test_assert_eq(0, pbl_string_list_count(list));

  list->serialized_byte_length = 3;
  // 4 empty strings
  pbl_test_assert_eq(4, pbl_string_list_count(list));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 1));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 2));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 3));

  // non-null-terminated string is treated as one string - this is the standard case
  // please note that the string will only be terminated if there's another \0 following
  // when deserializing the data, the deserializer will append the needed \0
  list->serialized_byte_length = 3;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = 'c'; // end of data
  list->data[3] = 'd';
  list->data[4] = '\0';
  pbl_test_assert_eq(1, pbl_string_list_count(list));
  pbl_test_assert_str_eq("abcd", pbl_string_list_get_at(list, 0));

  // 1 string (null terminated) => 2 strings, last is empty
  list->serialized_byte_length = 3;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = '\0'; // end of data
  list->data[3] = '\0';
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 1));

  // 2 strings (non-null terminated) - this is the standard case
  list->serialized_byte_length = 4;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = '\0';
  list->data[3] = 'c'; // end of data
  list->data[4] = '\0';
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("c", pbl_string_list_get_at(list, 1));

  // 3 strings (last two are is empty)
  list->serialized_byte_length = 4;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = '\0';
  list->data[3] = '\0'; // end of data
  list->data[4] = '\0';
  pbl_test_assert_eq(3, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 1));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 2));
  pbl_test_assert_str_eq(nullptr, pbl_string_list_get_at(list, 3));

  // 4 strings (first and last two are empty)
  list->serialized_byte_length = 4;
  list->data[0] = '\0';
  list->data[1] = 'b';
  list->data[2] = '\0';
  list->data[3] = '\0'; // end of data
  list->data[4] = '\0';
  pbl_test_assert_eq(4, pbl_string_list_count(list));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("b", pbl_string_list_get_at(list, 1));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 2));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 3));

  // 2 strings (last is not terminated and will fall through) will return 2 strings
  // when deserializing, the deserializer puts a \0 at the end
  // this case demonstrates the problem with incorrectly initialized data
  list->serialized_byte_length = 3;
  list->data[0] = 'a';
  list->data[1] = '\0';
  list->data[2] = 'b'; // end of data
  list->data[3] = 'c';
  list->data[4] = '\0';
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("a", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("bc", pbl_string_list_get_at(list, 1));

  // add a string to an empty string list
  list->serialized_byte_length = 0;
  pbl_string_list_add_string(list, 20, "hello", 10);
  pbl_test_assert_eq(5, list->serialized_byte_length);
  pbl_test_assert_eq(1, pbl_string_list_count(list));
  pbl_test_assert_str_eq("hello", pbl_string_list_get_at(list, 0));

  // add a string to string list with strings
  pbl_string_list_add_string(list, 20, "world", 10);
  pbl_test_assert_eq(11, list->serialized_byte_length);
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("world", pbl_string_list_get_at(list, 1));

  // truncated because of the max string size
  pbl_string_list_add_string(list, 20, "foobar", 3);
  pbl_test_assert_eq(15, list->serialized_byte_length);
  pbl_test_assert_eq(3, pbl_string_list_count(list));
  pbl_test_assert_str_eq("foo", pbl_string_list_get_at(list, 2));

  // truncated because of the max list size
  pbl_string_list_add_string(list, 20, "abc", 10);
  pbl_test_assert_eq(17, list->serialized_byte_length);
  pbl_test_assert_eq(4, pbl_string_list_count(list));
  pbl_test_assert_str_eq("a", pbl_string_list_get_at(list, 3));
}

PBL_TEST(string_list, get_at_past_the_last_string) {
  // "ab" and "c", as deserialized: in a block that ends with the terminator of the last string
  const char data[] = {'a', 'b', '\0', 'c', '\0'};
  struct pbl_string_list *list = malloc(sizeof(*list) + sizeof(data));
  list->serialized_byte_length = sizeof(data) - 1;
  memcpy(list->data, data, sizeof(data));

  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("c", pbl_string_list_get_at(list, 1));
  // There is no third string: not a pointer past the list
  pbl_test_assert_ptr_eq(pbl_string_list_get_at(list, 2), nullptr);
  pbl_test_assert_ptr_eq(pbl_string_list_get_at(list, 3), nullptr);

  free(list);
}
