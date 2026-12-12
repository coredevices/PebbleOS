/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/kernel/compiler.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/session.h>

#include <pbl_test.h>
#include <pebble/services/app_fetch_endpoint.h>

// Fakes
////////////////////////////////////
#include <fake_events.h>
#include <fake_pbl_malloc.h>
#include <fake_session.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////

typedef struct {
} EventServiceInfo;

void app_event_service_subscribe(EventServiceInfo *service_info) {
  return;
}

static void *s_last_notification;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &app_fetch_chan) {
    s_last_notification = data;
  }
}

void put_bytes_cancel(void) {
}

void put_bytes_expect_init(uint32_t timeout_ms) {
}

void app_storage_delete_bank(uint32_t bank) {
}

enum {
  APP_FETCH_INSTALL_COMMAND = 0x01,
};

enum {
  APP_FETCH_INSTALL_RESPONSE = 0x01,
};

typedef struct AppFetchData {
  struct pbl_pp_session *session;
  size_t length;
  uint8_t data[];
} AppFetchData;

typedef struct PBL_PACKED {
  uint8_t command;
  Uuid uuid;
  uint32_t app_id;
} AppFetchRequest;

extern void app_fetch_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                            size_t length);

static const uint16_t APP_FETCH_ENDPOINT_ID = 6001;

static const uint32_t app_id_1 = 42;
static const Uuid uuid_1 = {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e,
                            0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22, 0xb4};

struct fake_transport *s_transport;

/* Start of test */

PBL_TEST_SETUP(app_fetch_endpoint) {
  s_last_notification = nullptr;
  fake_comm_session_init();
  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  fake_transport_set_connected(s_transport, true /* connected */);
}

PBL_TEST_TEARDOWN(app_fetch_endpoint) {
  fake_transport_destroy(s_transport);
  s_transport = nullptr;
  fake_comm_session_cleanup();
  fake_sys_work_callbacks_cleanup();
}

/*************************************
 * Checking for valid INSERT command *
 *************************************/

static const uint8_t s_app_fetch_success[] = {
  // Message Header
  0x01, // APP_FETCH_INSTALL_RESPONSE
  0x01, // ACK: 0x01
};

static void prv_check_valid_app_fetch_request(uint16_t endpoint_id, const uint8_t *data,
                                              unsigned int data_length) {
  // AppFetchRequest request = *(AppFetchRequest *)data;
  PBL_LOG_DBG("sizeof: %lu length: %u", sizeof(AppFetchRequest), data_length);
  AppFetchRequest request = *(AppFetchRequest *)data;

  pbl_test_assert_eq(endpoint_id, APP_FETCH_ENDPOINT_ID);
  pbl_test_assert_eq(request.command, APP_FETCH_INSTALL_COMMAND);
  pbl_test_assert_eq(request.app_id, app_id_1);
  pbl_test_assert(uuid_equal(&request.uuid, &uuid_1));

  // if anything is planning on being done relating to this ACK, then it will be done after this
  app_fetch_protocol_msg_callback(pbl_pp_session_get_system(), s_app_fetch_success,
                                  sizeof(s_app_fetch_success));
}

PBL_TEST(app_fetch_endpoint, app_fetch_binaries) {
  // set the function that will validate the data in the send buffer
  fake_transport_set_sent_cb(s_transport, prv_check_valid_app_fetch_request);

  // queue of background work queue to send an app_fetch request
  app_fetch_binaries(&uuid_1, app_id_1, 0);

  // process background work queue events
  fake_sys_work_callbacks_invoke_pending();
  fake_comm_session_process_send_next();

  // if anything is planning on being done relating to the ACK sent back from phone,
  // then it should be checked here.
}

static void prv_fetch_complete_app() {
  app_fetch_binaries(&uuid_1, app_id_1, false);
  app_fetch_handle_put_bytes(&(struct put_bytes_report){
    .type = PUT_BYTES_REPORT_CLEANUP,
    .object_type = ObjectAppResources,
    .has_cookie = true,
  });
  fake_sys_work_callbacks_invoke_pending();
  app_fetch_handle_put_bytes(&(struct put_bytes_report){
    .type = PUT_BYTES_REPORT_CLEANUP,
    .object_type = ObjectWatchApp,
    .has_cookie = true,
  });
  fake_sys_work_callbacks_invoke_pending();
}

PBL_TEST(app_fetch_endpoint, fetch_complete) {
  prv_fetch_complete_app();

  pbl_test_assert_eq(AppFetchEventTypeFinish, app_fetch_event_type(s_last_notification));
}
