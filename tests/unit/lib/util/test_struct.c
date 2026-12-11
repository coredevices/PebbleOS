/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/struct.h>

#include <pbl_test.h>

typedef struct NullSafeFieldAccessTestStruct {
  int field_to_access;
  int *ptr_field_to_access;
} NullSafeFieldAccessTestStruct;

PBL_TEST(struct, null_safe_access_field) {
  // Passing in NULL for the struct ptr should return the default value
  // (supporting both pointer and non-pointer types)
  NullSafeFieldAccessTestStruct *null_ptr = nullptr;
  pbl_test_assert_eq(PBL_NULL_SAFE_FIELD_ACCESS(null_ptr, field_to_access, 1234), 1234);
  pbl_test_assert_ptr_eq(PBL_NULL_SAFE_FIELD_ACCESS(null_ptr, ptr_field_to_access, nullptr),
                         nullptr);

  int data = 1337;
  const NullSafeFieldAccessTestStruct test_struct = (NullSafeFieldAccessTestStruct){
    .field_to_access = data,
    .ptr_field_to_access = &data,
  };

  // Passing in a valid struct ptr should return the field
  // (supporting both pointer and non-pointer types)
  const int result = PBL_NULL_SAFE_FIELD_ACCESS(&test_struct, field_to_access, 1234);
  pbl_test_assert_eq(result, test_struct.field_to_access);
  const int *ptr_result = PBL_NULL_SAFE_FIELD_ACCESS(&test_struct, ptr_field_to_access, nullptr);
  pbl_test_assert_ptr_eq(ptr_result, test_struct.ptr_field_to_access);
}
