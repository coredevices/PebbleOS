/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <fff.h>
#include <pbl_test.h>

extern void app_order_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                            size_t length);

#define SESSION ((struct pbl_pp_session *)0x1234)

FAKE_VALUE_FUNC(int, pbl_pp_send, struct pbl_pp_session *, uint16_t, const uint8_t *, size_t,
                uint32_t);
FAKE_VOID_FUNC(write_uuid_list_to_file, const Uuid *, uint8_t);

static uint8_t s_result;
static Uuid s_written[4];

static int prv_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                    size_t length, uint32_t timeout_ms) {
  pbl_test_assert_ptr_eq(session, SESSION);
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_APP_ORDER);
  pbl_test_assert_eq(length, 1);
  s_result = data[0];
  return 0;
}

static void prv_write(const Uuid *list, uint8_t count) {
  pbl_test_assert_le(count, PBL_ARRAY_SIZE(s_written));
  if (count > 0) {
    memcpy(s_written, list, count * sizeof(Uuid));
  }
}

static void prv_receive(const uint8_t *data, size_t length) {
  app_order_protocol_msg_callback(SESSION, data, length);
}

PBL_TEST_SETUP(app_order_endpoint) {
  RESET_FAKE(pbl_pp_send);
  RESET_FAKE(write_uuid_list_to_file);
  pbl_pp_send_fake.custom_fake = prv_send;
  write_uuid_list_to_file_fake.custom_fake = prv_write;
  s_result = 0;
  memset(s_written, 0, sizeof(s_written));
}

PBL_TEST(app_order_endpoint, two_uuids) {
  uint8_t msg[2 + 2 * UUID_SIZE] = {0x01, 2};
  for (size_t i = 0; i < 2 * UUID_SIZE; i++) {
    msg[2 + i] = i;
  }
  prv_receive(msg, sizeof(msg));

  pbl_test_assert_eq(write_uuid_list_to_file_fake.call_count, 1);
  pbl_test_assert_eq(write_uuid_list_to_file_fake.arg1_val, 2);
  pbl_test_assert_mem_eq(s_written, &msg[2], 2 * UUID_SIZE);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_result, 0x01);
}

PBL_TEST(app_order_endpoint, empty_list) {
  const uint8_t msg[] = {0x01, 0};
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(write_uuid_list_to_file_fake.call_count, 1);
  pbl_test_assert_eq(write_uuid_list_to_file_fake.arg1_val, 0);
  pbl_test_assert_eq(s_result, 0x01);
}

PBL_TEST(app_order_endpoint, count_mismatch) {
  uint8_t msg[2 + UUID_SIZE] = {0x01, 2};
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(write_uuid_list_to_file_fake.call_count, 0);
  pbl_test_assert_eq(s_result, 0x03);
}

PBL_TEST(app_order_endpoint, truncated) {
  uint8_t msg[2 + UUID_SIZE] = {0x01, 1};
  // Empty, header only part, and a partial UUID
  prv_receive(msg, 0);
  pbl_test_assert_eq(s_result, 0x03);
  s_result = 0;
  prv_receive(msg, 1);
  pbl_test_assert_eq(s_result, 0x03);
  s_result = 0;
  prv_receive(msg, sizeof(msg) - 1);
  pbl_test_assert_eq(s_result, 0x03);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 3);
  pbl_test_assert_eq(write_uuid_list_to_file_fake.call_count, 0);
}

PBL_TEST(app_order_endpoint, unknown_command) {
  uint8_t msg[2 + UUID_SIZE] = {0x02, 1};
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(write_uuid_list_to_file_fake.call_count, 0);
  pbl_test_assert_eq(s_result, 0x02);
}
