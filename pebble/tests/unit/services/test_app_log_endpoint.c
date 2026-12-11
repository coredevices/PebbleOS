/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/logging/backend.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/uuid.h>

#include <applib/app_logging.h>
#include <fff.h>
#include <logging/logging_private.h>
#include <pbl_test.h>

extern void app_log_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t length);

#define SESSION ((struct pbl_pp_session *)0x1234)
#define SB      ((struct pbl_pp_send_buffer *)0x5678)

FAKE_VALUE_FUNC(struct pbl_pp_send_buffer *, pbl_pp_send_buffer_begin, struct pbl_pp_session *,
                uint16_t, size_t, uint32_t);
FAKE_VOID_FUNC(pbl_pp_send_buffer_end, struct pbl_pp_send_buffer *);

static struct pbl_pp_session *s_session;
static size_t s_stack_free;
static uint8_t s_sent[256];
static size_t s_sent_len;

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_session;
}

size_t pbl_stack_free(void) {
  return s_stack_free;
}

bool pbl_pp_send_buffer_write(struct pbl_pp_send_buffer *sb, const uint8_t *data, size_t length) {
  pbl_test_assert_ptr_eq(sb, SB);
  pbl_test_assert_le(s_sent_len + length, sizeof(s_sent));
  memcpy(&s_sent[s_sent_len], data, length);
  s_sent_len += length;
  return true;
}

void pbl_log_backend_enable(const struct pbl_log_backend *backend) {
  backend->state->enabled = true;
}

void pbl_log_backend_disable(const struct pbl_log_backend *backend) {
  backend->state->enabled = false;
}

bool pbl_log_backend_is_enabled(const struct pbl_log_backend *backend) {
  return backend->state->enabled;
}

static const Uuid s_uuid = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                            0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10};

static void prv_process(const struct pbl_log_msg *msg) {
  const struct pbl_log_backend *backend = PBL_LOG_BACKEND_GET(app_log);
  backend->api->process(backend, msg);
}

static void prv_command(uint8_t cmd) {
  app_log_protocol_msg_callback(SESSION, &cmd, 1);
}

PBL_TEST_SETUP(app_log_endpoint) {
  RESET_FAKE(pbl_pp_send_buffer_begin);
  RESET_FAKE(pbl_pp_send_buffer_end);
  pbl_pp_send_buffer_begin_fake.return_val = SB;
  s_session = SESSION;
  s_stack_free = 4096;
  s_sent_len = 0;
  prv_command(0);
}

PBL_TEST(app_log_endpoint, enable_disable) {
  pbl_test_assert(!app_log_is_bt_enabled());
  prv_command(1);
  pbl_test_assert(app_log_is_bt_enabled());
  // An unknown command changes nothing
  prv_command(2);
  pbl_test_assert(app_log_is_bt_enabled());
  prv_command(0);
  pbl_test_assert(!app_log_is_bt_enabled());
}

PBL_TEST(app_log_endpoint, empty_message) {
  prv_command(1);
  app_log_protocol_msg_callback(SESSION, nullptr, 0);
  pbl_test_assert(app_log_is_bt_enabled());
}

PBL_TEST(app_log_endpoint, sends_app_message) {
  const struct pbl_log_msg msg = {
    .file = "a_rather_long_file_name.c",
    .text = "hello",
    .app_uuid = (const uint8_t *)&s_uuid,
    .timestamp = 0x11223344,
    .line = 0x0102,
    .level = 50,
    .text_len = 5,
  };
  prv_process(&msg);

  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_send_buffer_begin_fake.arg0_val, SESSION);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.arg1_val, PBL_PP_ENDPOINT_APP_LOG);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.arg2_val,
                     sizeof(Uuid) + sizeof(LogBinaryMessage) + 5);
  pbl_test_assert_eq(pbl_pp_send_buffer_end_fake.call_count, 1);
  pbl_test_assert_eq(s_sent_len, sizeof(Uuid) + sizeof(LogBinaryMessage) + 5);

  pbl_test_assert_mem_eq(s_sent, &s_uuid, sizeof(Uuid));
  LogBinaryMessage header;
  memcpy(&header, &s_sent[sizeof(Uuid)], sizeof(header));
  pbl_test_assert_eq(pbl_be32_to_cpu(header.timestamp), 0x11223344);
  pbl_test_assert_eq(header.log_level, 50);
  pbl_test_assert_eq(header.message_length, 5);
  pbl_test_assert_eq(pbl_be16_to_cpu(header.line_number), 0x0102);
  // The file name is cut to the field, without a NUL
  pbl_test_assert_mem_eq(header.filename, "a_rather_long_fi", sizeof(header.filename));
  pbl_test_assert_mem_eq(&s_sent[sizeof(Uuid) + sizeof(header)], "hello", 5);
}

PBL_TEST(app_log_endpoint, skips_system_messages) {
  const struct pbl_log_msg msg = {.file = "f.c", .text = "x", .text_len = 1};
  prv_process(&msg);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.call_count, 0);
}

PBL_TEST(app_log_endpoint, skips_low_stack) {
  s_stack_free = 400;
  const struct pbl_log_msg msg =
      {.file = "f.c", .text = "x", .text_len = 1, .app_uuid = (const uint8_t *)&s_uuid};
  prv_process(&msg);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.call_count, 0);
}

PBL_TEST(app_log_endpoint, skips_without_session) {
  s_session = nullptr;
  const struct pbl_log_msg msg =
      {.file = "f.c", .text = "x", .text_len = 1, .app_uuid = (const uint8_t *)&s_uuid};
  prv_process(&msg);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.call_count, 0);
}

PBL_TEST(app_log_endpoint, no_send_buffer) {
  pbl_pp_send_buffer_begin_fake.return_val = nullptr;
  const struct pbl_log_msg msg =
      {.file = "f.c", .text = "x", .text_len = 1, .app_uuid = (const uint8_t *)&s_uuid};
  prv_process(&msg);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_fake.call_count, 1);
  pbl_test_assert_eq(s_sent_len, 0);
  pbl_test_assert_eq(pbl_pp_send_buffer_end_fake.call_count, 0);
}
