/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/nvmem/driver.h>
#include <pbl/drivers/socinfo/driver.h>

#include <pbl_test.h>

static const uint8_t s_otp[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static int s_nvmem_init_ret;

static int prv_nvmem_init(const struct pbl_device *dev) {
  return s_nvmem_init_ret;
}

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  memcpy(val, &s_otp[offset], bytes);
  return 0;
}

static const struct pbl_nvmem_ops s_nvmem_ops = {
  .reg_read = prv_reg_read,
};

PBL_DEVICE_STATE_DEFINE(s_nvmem);
static const struct pbl_nvmem s_nvmem =
    PBL_NVMEM_INIT(s_nvmem, "otp", prv_nvmem_init, nullptr, &s_nvmem_ops, 16, 1, 1);

PBL_SOCINFO_DEFINE(s_si, "socinfo", &s_nvmem, PBL_NVMEM_CELL(&s_nvmem, 4, 8));

PBL_TEST_SETUP(socinfo) {
  s_nvmem_device_state = (struct pbl_device_state){0};
  s_si_device_state = (struct pbl_device_state){0};
  s_nvmem_init_ret = 0;
}

PBL_TEST(socinfo, unique_id) {
  uint8_t uid[8] = {0};
  static const uint8_t expected[8] = {4, 5, 6, 7, 8, 9, 10, 11};

  pbl_test_assert_eq(pbl_device_init(&s_si.dev), 0);
  pbl_test_assert_eq(pbl_socinfo_get_unique_id_size(&s_si), 8);
  pbl_test_assert_eq(pbl_socinfo_get_unique_id(&s_si, uid, sizeof(uid)), 0);
  pbl_test_assert_mem_eq(uid, expected, sizeof(uid));
}

PBL_TEST(socinfo, buffer_too_small) {
  uint8_t uid[7] = {0};

  pbl_test_assert_eq(pbl_device_init(&s_si.dev), 0);
  pbl_test_assert_eq(pbl_socinfo_get_unique_id(&s_si, uid, sizeof(uid)), -EINVAL);
}

PBL_TEST(socinfo, not_ready) {
  uint8_t uid[8] = {0};

  pbl_test_assert_eq(pbl_socinfo_get_unique_id_size(&s_si), 8);
  pbl_test_assert_eq(pbl_socinfo_get_unique_id(&s_si, uid, sizeof(uid)), -ENODEV);
}

PBL_TEST(socinfo, memory_unavailable) {
  uint8_t uid[8] = {0};

  s_nvmem_init_ret = -EIO;
  pbl_test_assert_ne(pbl_device_init(&s_si.dev), 0);
  pbl_test_assert_eq(pbl_socinfo_get_unique_id(&s_si, uid, sizeof(uid)), -ENODEV);
}
