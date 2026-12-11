/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/circular_buffer.h>
#include <pbl/util/list.h>

#include <fake_pbl_malloc.h>
#include <fake_session.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/services/audio_endpoint.h>
#include <pebble/services/audio_endpoint_private.h>

extern void audio_endpoint_protocol_msg_callback(struct pbl_pp_session *session,
                                                 const uint8_t *data, size_t size);

static AudioEndpointSessionId s_session_id;

static uint8_t s_test_frame[] = {
  0x01,
  0x02,
  0x03,
  0x04,
};

static struct pbl_pp_session *s_session;

static void prv_test_data_transfer_msg(uint16_t endpoint_id, const uint8_t *data,
                                       unsigned int length) {
  DataTransferMsg *msg = (DataTransferMsg *)data;

  pbl_test_assert(msg->msg_id == MsgIdDataTransfer);
  pbl_test_assert(msg->session_id == s_session_id);

  for (unsigned int i = 0; i < msg->frame_count;
       i += (sizeof(msg->frame_count) + sizeof(s_test_frame))) {
    pbl_test_assert(msg->frames[i] == sizeof(s_test_frame));

    for (unsigned int j = 0; j < sizeof(s_test_frame); j++) {
      pbl_test_assert(msg->frames[i + sizeof(msg->frame_count) + j] == s_test_frame[j]);
    }
  }
}

static void prv_test_stop_transfer_msg(uint16_t endpoint_id, const uint8_t *data,
                                       unsigned int length) {
  StopTransferMsg *msg = (StopTransferMsg *)data;

  pbl_test_assert(msg->msg_id == MsgIdStopTransfer);
  pbl_test_assert(msg->session_id == s_session_id);
}

static void prv_test_stop_transfer_callback(AudioEndpointSessionId session_id) {
  pbl_test_assert(session_id == s_session_id);
}

struct fake_transport *s_transport;

PBL_TEST_SETUP(audio_endpoint) {
  fake_comm_session_init();
  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  s_session = fake_transport_set_connected(s_transport, true);

  s_session_id = audio_endpoint_setup_transfer(prv_test_stop_transfer_callback);
  pbl_test_assert(s_session_id != AUDIO_ENDPOINT_SESSION_INVALID_ID);
}

PBL_TEST(audio_endpoint, session_control) {
  // Test that it is not possible to start another transfer session if one is already on-going:
  AudioEndpointSessionId session_id = audio_endpoint_setup_transfer(nullptr);
  pbl_test_assert(session_id == AUDIO_ENDPOINT_SESSION_INVALID_ID);

  audio_endpoint_stop_transfer(s_session_id);
  fake_transport_set_sent_cb(s_transport, prv_test_stop_transfer_msg);
  fake_comm_session_process_send_next();
}

PBL_TEST(audio_endpoint, buffer_overflow) {
  // add a huge number of frames (1 kB) to the buffer to cause it to overflow
  for (unsigned int i = 0; i < 1024 / (sizeof(DataTransferMsg) + sizeof(s_test_frame)); i++) {
    audio_endpoint_add_frame(s_session_id, s_test_frame, sizeof(s_test_frame));
  }
  fake_transport_set_sent_cb(s_transport, prv_test_data_transfer_msg);
  fake_comm_session_process_send_next();

  audio_endpoint_stop_transfer(s_session_id);
  fake_transport_set_sent_cb(s_transport, prv_test_stop_transfer_msg);
  fake_comm_session_process_send_next();
}

PBL_TEST(audio_endpoint, remote_stop_transfer) {
  StopTransferMsg *msg = (StopTransferMsg *)malloc(sizeof(StopTransferMsg));
  msg->msg_id = MsgIdStopTransfer;
  msg->session_id = s_session_id;
  audio_endpoint_protocol_msg_callback(s_session, (uint8_t *)msg, sizeof(StopTransferMsg));
  fake_sys_work_callbacks_invoke_pending();
  free(msg);
}

PBL_TEST(audio_endpoint, active_mode_trigger_repeats_until_stopped) {
  struct pbl_delayed_work *trigger = fake_work_get_next();

  pbl_test_assert(trigger != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(trigger), 9900);

  fake_work_fire(trigger);
  pbl_test_assert(fake_work_is_scheduled(trigger));
  fake_sys_work_callbacks_invoke_pending();

  audio_endpoint_cancel_transfer(s_session_id);
  pbl_test_assert(!fake_work_is_scheduled(trigger));
}

PBL_TEST_TEARDOWN(audio_endpoint) {
  fake_comm_session_cleanup();
  fake_sys_work_callbacks_cleanup();
  s_transport = nullptr;

  fake_pbl_malloc_check_net_allocs();
  fake_pbl_malloc_clear_tracking();
}
