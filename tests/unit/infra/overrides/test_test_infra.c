/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>

int default_only_define(void);
int overridden_define(void);
int custom_only_define(void);

PBL_TEST(test_infra, default_override_header) {
  // Check that the header in the default override directory was included.
  pbl_test_assert(default_only_define());
}

PBL_TEST(test_infra, overridden_custom_header) {
  // Check that the header in the custom override directory shadowed the default
  // override directory's version.
  pbl_test_assert(overridden_define() == 42);
}

PBL_TEST(test_infra, custom_only_header) {
  // Check that the header only in the custom override directory was included.
  pbl_test_assert(custom_only_define());
}
