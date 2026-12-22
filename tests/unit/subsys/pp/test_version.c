/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "pp_private.h"

#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/transport.h>

#include <pbl_test.h>

extern const struct pbl_pp_endpoint pbl_pp_endpoint_0x0011;

// Fakes
////////////////////////////////////////////////////////////////////////////////////////////////////

#include <fake_pbl_malloc.h>

static struct pbl_pp_session s_session;

static int s_requests_sent;
int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  pbl_test_assert_ptr_eq(session, &s_session);
  pbl_test_assert_eq(endpoint_id, PBL_PP_ENDPOINT_REMOTE_VERSION);
  pbl_test_assert_eq(length, 1);
  pbl_test_assert_eq(*data, 0x00 /* Request */);
  ++s_requests_sent;
  return 0;
}

static int s_set_capabilities_count;
static uint64_t s_capabilities;
void pbl_pp_session_set_capabilities(struct pbl_pp_session *session, uint64_t capabilities) {
  pbl_test_assert_ptr_eq(session, &s_session);
  ++s_set_capabilities_count;
  s_capabilities = capabilities;
}

static int s_set_remote_os_count;
static enum pbl_pp_remote_os s_remote_os;
void pbl_pp__session_set_remote_os(struct pbl_pp_session *session, enum pbl_pp_remote_os os) {
  pbl_test_assert_ptr_eq(session, &s_session);
  ++s_set_remote_os_count;
  s_remote_os = os;
}

static void (*s_main_callback)(void *data);
static void *s_main_callback_data;

void pbl_pp_main_call(void (*callback)(void *data), void *data) {
  pbl_test_assert_ptr_eq(s_main_callback, nullptr);
  s_main_callback = callback;
  s_main_callback_data = data;
}

// Helpers
////////////////////////////////////////////////////////////////////////////////////////////////////

#define HEADER_V1                                              \
  0x00, 0x00, 0x00, 0x00,     /* Deprecated library version */ \
      0x00, 0x00, 0x00, 0x00, /* Deprecated capabilities */    \
      0x00, 0x00, 0x00, 0x02  /* Platform bitfield: Android */

static void prv_receive(const uint8_t *data, size_t length) {
  pbl_pp_endpoint_0x0011.handler(&s_session, data, length);
}

static void prv_receive_v3_response(uint32_t capabilities) {
  const uint8_t response[] = {
    0x01, // Response
    HEADER_V1,
    0x02, // Response version
    3,
    2,
    1,
    capabilities & 0xff,
    (capabilities >> 8) & 0xff,
    (capabilities >> 16) & 0xff,
    (capabilities >> 24) & 0xff,
  };
  prv_receive(response, sizeof(response));
}

// Tests
////////////////////////////////////////////////////////////////////////////////////////////////////

static const uint32_t EXPECTED_CAPABILITIES = PBL_PP_CAP_APP_MESSAGE_8K | PBL_PP_CAP_VOICE_API;

PBL_TEST_SETUP(version) {
  s_set_remote_os_count = 0;
  s_session = (struct pbl_pp_session){};
  s_requests_sent = 0;
  s_set_capabilities_count = 0;
  s_capabilities = 0;
  s_main_callback = nullptr;
  s_main_callback_data = nullptr;
}

PBL_TEST_TEARDOWN(version) {
  fake_pbl_malloc_clear_tracking();
}

PBL_TEST(version, endpoint) {
  pbl_test_assert_eq(pbl_pp_endpoint_0x0011.id, PBL_PP_ENDPOINT_REMOTE_VERSION);
  pbl_test_assert_eq(pbl_pp_endpoint_0x0011.task, PBL_PP_HANDLER_MAIN);
  pbl_test_assert_ptr_eq(pbl_pp_endpoint_0x0011.receiver, nullptr);
}

PBL_TEST(version, request_sent_on_main) {
  pbl_pp__version_request(&s_session);
  pbl_test_assert_eq(s_requests_sent, 0);
  pbl_test_assert(s_main_callback);

  s_main_callback(s_main_callback_data);
  pbl_test_assert_eq(s_requests_sent, 1);
}

PBL_TEST(version, receive_invalid_msg) {
  const uint8_t invalid_msg = 0xff;
  prv_receive(&invalid_msg, sizeof(invalid_msg));
  prv_receive(&invalid_msg, 0);
  pbl_test_assert_eq(s_set_remote_os_count, 0);
  pbl_test_assert_eq(s_set_capabilities_count, 0);
}

PBL_TEST(version, receive_too_short_response) {
  const uint8_t response[] = {0x01, 0x00, 0x00};
  prv_receive(response, sizeof(response));
  pbl_test_assert_eq(s_set_remote_os_count, 0);
  pbl_test_assert_eq(s_set_capabilities_count, 0);
}

PBL_TEST(version, receive_response) {
  prv_receive_v3_response(EXPECTED_CAPABILITIES);

  pbl_test_assert_eq(s_set_remote_os_count, 1);
  pbl_test_assert_eq(s_remote_os, PBL_PP_REMOTE_OS_ANDROID);
  pbl_test_assert_eq(s_set_capabilities_count, 1);
  pbl_test_assert_eq(s_capabilities, EXPECTED_CAPABILITIES);
}

PBL_TEST(version, v1_response_has_no_capabilities) {
  const uint8_t response[] = {0x01, HEADER_V1};
  s_capabilities = ~0U;
  prv_receive(response, sizeof(response));

  pbl_test_assert_eq(s_set_capabilities_count, 1);
  pbl_test_assert_eq(s_capabilities, 0);
  pbl_test_assert_eq(s_set_remote_os_count, 1);
}

PBL_TEST(version, v2_response_has_no_capabilities) {
  const uint8_t response[] = {0x01, HEADER_V1, 0x02, 2, 0, 1};
  s_capabilities = ~0U;
  prv_receive(response, sizeof(response));

  pbl_test_assert_eq(s_set_capabilities_count, 1);
  pbl_test_assert_eq(s_capabilities, 0);
}

PBL_TEST(version, receive_high_capabilities) {
  const uint8_t response[] = {0x01, HEADER_V1, 2, 4, 4, 2, 1, 0, 0, 0x80, 1, 0, 0, 0};
  prv_receive(response, sizeof(response));
  const struct pbl_pp_capabilities caps = {.flags = s_capabilities};
  pbl_test_assert(caps.chat_history_support && caps.time64_support && caps.run_state_support);
  pbl_test_assert(s_capabilities == (PBL_PP_CAP_CHAT_HISTORY | 0x80000001U));
  prv_receive(response, sizeof(response) - 1);
  pbl_test_assert(s_capabilities == 0x80000001U);
}
