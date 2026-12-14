/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/firmware/firmware.h>

#include <pbl_test.h>

static const uint8_t s_a[] = {1, 2, 3};
static const uint8_t s_b[] = {4};

const struct pbl_firmware_builtin pbl_firmware_builtins[] = {
  {.name = "vendor/a.bin", .data = s_a, .size = sizeof(s_a)},
  {.name = "vendor/b.bin", .data = s_b, .size = sizeof(s_b)},
};

const size_t pbl_firmware_num_builtins = 2U;

PBL_TEST(firmware, request_builtin) {
  struct pbl_firmware fw;

  pbl_test_assert_eq(pbl_firmware_request("vendor/b.bin", &fw), 0);
  pbl_test_assert_ptr_eq(fw.data, s_b);
  pbl_test_assert_eq(fw.size, sizeof(s_b));

  pbl_firmware_release(&fw);
  pbl_test_assert_ptr_eq(fw.data, nullptr);
  pbl_test_assert_eq(fw.size, 0U);
}

PBL_TEST(firmware, request_unknown) {
  struct pbl_firmware fw;

  pbl_test_assert_eq(pbl_firmware_request("vendor/a", &fw), -ENOENT);
  pbl_test_assert_eq(pbl_firmware_request("vendor/a.bin.old", &fw), -ENOENT);
}
