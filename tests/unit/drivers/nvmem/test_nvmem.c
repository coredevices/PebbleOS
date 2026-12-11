/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/nvmem/driver.h>

#include <pbl_test.h>

#define MEM_SIZE 16U

static uint8_t s_mem[MEM_SIZE];
static int s_read_calls;
static int s_read_ret;

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  s_read_calls++;
  if (s_read_ret != 0) {
    return s_read_ret;
  }

  memcpy(val, &s_mem[offset], bytes);

  return 0;
}

static const struct pbl_nvmem_ops s_ops = {
  .reg_read = prv_reg_read,
};

PBL_DEVICE_STATE_DEFINE(s_nvmem);
static const struct pbl_nvmem s_nvmem =
    PBL_NVMEM_INIT(s_nvmem, "mem", nullptr, nullptr, &s_ops, MEM_SIZE, 4U, 4U);

PBL_DEVICE_STATE_DEFINE(s_nvmem_not_init);
static const struct pbl_nvmem s_nvmem_not_init =
    PBL_NVMEM_INIT(s_nvmem_not_init, "absent", nullptr, nullptr, &s_ops, MEM_SIZE, 4U, 4U);

static const struct pbl_nvmem_cell s_cell = PBL_NVMEM_CELL(&s_nvmem, 8U, 4U);
static const struct pbl_nvmem_cell s_cell_oob = PBL_NVMEM_CELL(&s_nvmem, 12U, 8U);

PBL_TEST_SETUP(nvmem) {
  for (size_t i = 0U; i < MEM_SIZE; i++) {
    s_mem[i] = (uint8_t)i;
  }
  s_read_calls = 0;
  s_read_ret = 0;
  pbl_test_assert_eq(pbl_device_init(&s_nvmem.dev), 0);
}

PBL_TEST(nvmem, device_read) {
  uint8_t buf[MEM_SIZE];

  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 4U, 8U, buf), 0);
  pbl_test_assert_eq(buf[0], 4);
  pbl_test_assert_eq(buf[7], 11);
}

PBL_TEST(nvmem, device_read_whole) {
  uint8_t buf[MEM_SIZE];

  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 0U, MEM_SIZE, buf), 0);
  pbl_test_assert_eq(buf[MEM_SIZE - 1U], MEM_SIZE - 1U);
}

PBL_TEST(nvmem, device_read_rejects_bad_geometry) {
  uint8_t buf[MEM_SIZE];

  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 2U, 4U, buf), -EINVAL);
  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 0U, 3U, buf), -EINVAL);
  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 0U, 0U, buf), -EINVAL);
  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 12U, 8U, buf), -EINVAL);
  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, MEM_SIZE, 4U, buf), -EINVAL);
  pbl_test_assert_eq(s_read_calls, 0);
}

PBL_TEST(nvmem, device_read_not_ready) {
  uint8_t buf[4];

  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem_not_init, 0U, 4U, buf), -ENODEV);
  pbl_test_assert_eq(s_read_calls, 0);
}

PBL_TEST(nvmem, provider_error) {
  uint8_t buf[4];

  s_read_ret = -ETIMEDOUT;
  pbl_test_assert_eq(pbl_nvmem_device_read(&s_nvmem, 0U, 4U, buf), -ETIMEDOUT);
  pbl_test_assert_eq(pbl_nvmem_cell_read(&s_cell, buf, sizeof(buf)), -ETIMEDOUT);
}

PBL_TEST(nvmem, cell_read) {
  uint8_t buf[8];

  pbl_test_assert_eq(pbl_nvmem_cell_read(&s_cell, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(buf[0], 8);
  pbl_test_assert_eq(buf[3], 11);
}

PBL_TEST(nvmem, cell_read_small_buffer) {
  uint8_t buf[3];

  pbl_test_assert_eq(pbl_nvmem_cell_read(&s_cell, buf, sizeof(buf)), -EINVAL);
  pbl_test_assert_eq(s_read_calls, 0);
}

PBL_TEST(nvmem, cell_read_out_of_bounds) {
  uint8_t buf[8];

  pbl_test_assert_eq(pbl_nvmem_cell_read(&s_cell_oob, buf, sizeof(buf)), -EINVAL);
}

PBL_TEST(nvmem, cell_get_size) {
  pbl_test_assert_eq(pbl_nvmem_cell_get_size(&s_cell), 4);
}
