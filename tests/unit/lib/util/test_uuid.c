/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/uuid.h>

#include <fake_rtc.h>
#include <pbl_test.h>

PBL_TEST(uuid, equal) {
  const Uuid system = UUID_SYSTEM;
  const Uuid invalid = UUID_INVALID;

  pbl_test_assert(uuid_equal(&system, &system));
  pbl_test_assert(uuid_equal(&invalid, &invalid));
  pbl_test_assert(!uuid_equal(&system, &invalid));

  const Uuid test_uuid_1 = (Uuid){0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5};

  // Different at the start
  Uuid test_uuid_2 = test_uuid_1;
  ++test_uuid_2.byte0;

  // Different at the end
  Uuid test_uuid_3 = test_uuid_1;
  ++test_uuid_3.byte15;

  pbl_test_assert(uuid_equal(&test_uuid_1, &test_uuid_1));
  pbl_test_assert(uuid_equal(&test_uuid_2, &test_uuid_2));
  pbl_test_assert(uuid_equal(&test_uuid_3, &test_uuid_3));
  pbl_test_assert(!uuid_equal(&test_uuid_1, &test_uuid_2));
  pbl_test_assert(!uuid_equal(&test_uuid_1, &test_uuid_3));
}

PBL_TEST(uuid, invalid) {
  const Uuid system = UUID_SYSTEM;
  const Uuid invalid = UUID_INVALID;

  const Uuid test_uuid_1 = (Uuid){0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5};

  pbl_test_assert(uuid_is_invalid(&invalid));
  pbl_test_assert(!uuid_is_invalid(&system));
  pbl_test_assert(!uuid_is_invalid(&test_uuid_1));
}

PBL_TEST(uuid, string) {
  char buffer[UUID_STRING_BUFFER_LENGTH];

  const Uuid test_uuid_1 = (Uuid){0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5};

  uuid_to_string(&test_uuid_1, buffer);
  pbl_test_assert_str_eq(buffer, "{00010203-0405-0607-0809-000102030405}");

  const Uuid system = UUID_SYSTEM;
  uuid_to_string(&system, buffer);
  pbl_test_assert_str_eq(buffer, "{00000000-0000-0000-0000-000000000000}");

  const Uuid invalid = UUID_INVALID;
  uuid_to_string(&invalid, buffer);
  pbl_test_assert_str_eq(buffer, "{ffffffff-ffff-ffff-ffff-ffffffffffff}");

  uuid_to_string(nullptr, buffer);
  pbl_test_assert_str_eq(buffer, "{NULL UUID}");
}
