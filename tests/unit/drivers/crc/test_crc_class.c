/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/crc/driver.h>

#include <pbl_test.h>

static int s_init_ret;
static const void *s_data;
static size_t s_len;

static int prv_init(const struct pbl_crc *crc) {
  return s_init_ret;
}

static size_t prv_crc16_xmodem(const struct pbl_crc *crc, uint16_t *value, const void *data,
                               size_t len) {
  *value = 0x1616;
  s_data = data;
  s_len = len;
  return len & ~3U;
}

static size_t prv_crc32(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len) {
  *value = 0x32323232;
  s_data = data;
  s_len = len;
  return len;
}

static size_t prv_crc32_legacy(const struct pbl_crc *crc, uint32_t *reg, const void *data,
                               size_t len) {
  *reg = 0x1e6ac1;
  s_data = data;
  s_len = len;
  return len - 1U;
}

static const struct pbl_crc_ops s_full_ops = {
  .init = prv_init,
  .crc16_xmodem = prv_crc16_xmodem,
  .crc32 = prv_crc32,
  .crc32_legacy = prv_crc32_legacy,
};

static const struct pbl_crc_ops s_none_ops = {0};

PBL_CRC_STATE_DEFINE(s_crc);
static const struct pbl_crc s_crc = PBL_CRC_INIT(s_crc, "crc", nullptr, &s_full_ops);

PBL_CRC_STATE_DEFINE(s_none);
static const struct pbl_crc s_none = PBL_CRC_INIT(s_none, "none", nullptr, &s_none_ops);

static const uint8_t s_buf[10];

PBL_TEST_SETUP(crc) {
  s_crc_device_state = (struct pbl_device_state){0};
  s_none_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_data = nullptr;
  s_len = 0;
}

PBL_TEST(crc, offloads_when_ready) {
  uint16_t v16 = 0;
  uint32_t v32 = 0;
  uint32_t reg = 0;

  pbl_test_assert_eq(pbl_device_init(&s_crc.dev), 0);

  pbl_test_assert_eq(pbl_crc_crc16_xmodem(&s_crc, &v16, s_buf, 10), 8);
  pbl_test_assert_eq(v16, 0x1616);
  pbl_test_assert_ptr_eq(s_data, s_buf);
  pbl_test_assert_eq(s_len, 10);

  pbl_test_assert_eq(pbl_crc_crc32(&s_crc, &v32, s_buf, 6), 6);
  pbl_test_assert_eq(v32, 0x32323232);
  pbl_test_assert_eq(s_len, 6);

  pbl_test_assert_eq(pbl_crc_crc32_legacy(&s_crc, &reg, s_buf, 4), 3);
  pbl_test_assert_eq(reg, 0x1e6ac1);
}

PBL_TEST(crc, nothing_done_before_init) {
  uint16_t v16 = 1;
  uint32_t v32 = 2;

  pbl_test_assert_eq(pbl_crc_crc16_xmodem(&s_crc, &v16, s_buf, 10), 0);
  pbl_test_assert_eq(pbl_crc_crc32(&s_crc, &v32, s_buf, 10), 0);
  pbl_test_assert_eq(pbl_crc_crc32_legacy(&s_crc, &v32, s_buf, 10), 0);
  pbl_test_assert_eq(v16, 1);
  pbl_test_assert_eq(v32, 2);
  pbl_test_assert_ptr_eq(s_data, nullptr);
}

PBL_TEST(crc, nothing_done_after_failed_init) {
  uint32_t v32 = 2;

  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_crc.dev), -EIO);
  pbl_test_assert_eq(pbl_crc_crc32(&s_crc, &v32, s_buf, 10), 0);
  pbl_test_assert_ptr_eq(s_data, nullptr);
}

PBL_TEST(crc, missing_algorithms) {
  uint16_t v16 = 1;
  uint32_t v32 = 2;

  pbl_test_assert_eq(pbl_device_init(&s_none.dev), 0);
  pbl_test_assert_eq(pbl_crc_crc16_xmodem(&s_none, &v16, s_buf, 10), 0);
  pbl_test_assert_eq(pbl_crc_crc32(&s_none, &v32, s_buf, 10), 0);
  pbl_test_assert_eq(pbl_crc_crc32_legacy(&s_none, &v32, s_buf, 10), 0);
  pbl_test_assert_eq(v16, 1);
  pbl_test_assert_eq(v32, 2);
}
