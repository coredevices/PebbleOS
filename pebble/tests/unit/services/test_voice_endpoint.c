/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <fake_session.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/services/audio_endpoint.h>
#include <pebble/services/voice/transcription.h>
#include <pebble/services/voice/voice.h>
#include <pebble/services/voice_endpoint.h>
#include <pebble/services/voice_endpoint_private.h>

extern void voice_endpoint_protocol_msg_callback(struct pbl_pp_session *session,
                                                 const uint8_t *data, size_t size);

static VoiceEndpointSessionType s_session_type;
static VoiceEndpointResult s_session_result;
static Transcription *s_transcription = nullptr;
static AudioEndpointSessionId s_session_id;
static bool s_app_initiated;
static Uuid s_app_uuid;
static uint8_t s_num_attributes;
static int s_num_dictation_results;
static char *s_reminder_str = nullptr;
static time_t s_timestamp;
static VoiceEndpointService s_retry_service;
static int s_retry_count;

static const Uuid s_uuid_invalid = UUID_INVALID;

static struct fake_transport *s_transport;

// Stubs

void voice_handle_session_setup_result(VoiceEndpointResult result,
                                       VoiceEndpointSessionType session_type, bool app_initiated) {
  s_session_type = session_type;
  s_session_result = result;
  s_app_initiated = app_initiated;
}

void voice_handle_dictation_result(VoiceEndpointResult result, AudioEndpointSessionId session_id,
                                   Transcription *transcription, bool app_initiated,
                                   Uuid *app_uuid) {
  s_num_dictation_results++;
  if (s_transcription) {
    free(s_transcription);
  }
  s_session_id = session_id;
  s_session_result = result;
  if (transcription && (result == VoiceEndpointResultSuccess)) {
    size_t size = sizeof(Transcription);
    uint8_t *end = (uint8_t *)transcription_iterate_sentences(
        transcription->sentences, transcription->sentence_count, nullptr, nullptr);
    size += end - (uint8_t *)transcription->sentences;
    s_transcription = malloc(size);
    memcpy(s_transcription, transcription, size);
  } else {
    s_transcription = nullptr;
  }
  if (app_uuid) {
    memcpy(&s_app_uuid, app_uuid, sizeof(Uuid));
  }
  s_app_initiated = app_initiated;
}

void voice_handle_nlp_result(VoiceEndpointResult result, AudioEndpointSessionId session_id,
                             char *reminder, time_t timestamp) {
  if (s_reminder_str) {
    free(s_reminder_str);
    s_reminder_str = nullptr;
  }
  if (reminder) {
    s_reminder_str = malloc(strlen(reminder) + 1);
    strcpy(s_reminder_str, reminder);
  }

  s_timestamp = timestamp;
  s_session_result = result;
  s_session_id = session_id;
}

void voice_handle_service_retry(AudioEndpointSessionId session_id, VoiceEndpointService service) {
  s_retry_service = service;
  s_session_id = session_id;
  s_retry_count++;
}

// setup and teardown
PBL_TEST_SETUP(voice_endpoint) {
  s_session_type = 0;
  s_session_result = -1;
  s_session_id = AUDIO_ENDPOINT_SESSION_INVALID_ID;

  s_app_initiated = false;
  s_app_uuid = UUID_INVALID;

  s_timestamp = 0;
  s_retry_count = 0;

  fake_comm_session_init();
  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  fake_transport_set_connected(s_transport, true);
}

PBL_TEST_TEARDOWN(voice_endpoint) {
  fake_sys_work_callbacks_cleanup();
  fake_comm_session_cleanup();
  if (s_transcription) {
    free(s_transcription);
    s_transcription = nullptr;
  }
  if (s_reminder_str) {
    free(s_reminder_str);
    s_reminder_str = nullptr;
  }
}

// tests

static void prv_test_session_setup_msg(uint16_t endpoint_id, const uint8_t *data,
                                       unsigned int length) {
  pbl_test_assert_eq(endpoint_id, 11000);

  size_t expected_len = sizeof(SessionSetupMsg) + sizeof(struct pbl_generic_attr) +
                        sizeof(AudioTransferInfoSpeex) +
                        (s_app_initiated ? (sizeof(struct pbl_generic_attr) + sizeof(Uuid)) : 0);
  pbl_test_assert_eq(length, expected_len);

  SessionSetupMsg *msg = (SessionSetupMsg *)data;
  pbl_test_assert_eq(msg->msg_id, MsgIdSessionSetup);
  pbl_test_assert_eq(msg->session_type, s_session_type);
  pbl_test_assert_eq(msg->session_id, s_session_id);
  pbl_test_assert_eq(msg->attr_list.num_attributes, s_num_attributes);

  bool app_initiated = msg->flags.app_initiated != 0;
  pbl_test_assert_eq((bool)(app_initiated), (bool)(s_app_initiated));
  // Only dictation sessions accept a service retry
  pbl_test_assert_eq((bool)(msg->flags.service_retry_support != 0),
                     (bool)(s_session_type == VoiceEndpointSessionTypeDictation));

  if (!app_initiated) {
    uint8_t expected_attr_data[] = {
      0x01,       // attribute id - attribute info speex
      0x1D, 0x00, // attribute length
      '1',  '.',  '2', 'r', 'c', '1',  0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,   0,   0,   0x80, 0x3e, 0x00, 0x00, 0x00, 0x32, 0x04, 0x40, 0x01,
    };

    pbl_test_assert_mem_eq(msg->attr_list.attributes, expected_attr_data,
                           sizeof(expected_attr_data));
  } else {
    uint8_t expected_attr_data[] = {
      0x03, // attribute id - app uuid
      (uint8_t)sizeof(Uuid),
      0x00,
      0xa8,
      0xc5,
      0x63,
      0x17,
      0xa2,
      0x89,
      0x46,
      0x5c,
      0xbe,
      0xf1,
      0x5b,
      0x98,
      0x0d,
      0xfd,
      0xb0,
      0x8a,

      0x01, // attribute id - attribute info speex
      0x1D,
      0x00, // attribute length
      '1',
      '.',
      '2',
      'r',
      'c',
      '1',
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0x80,
      0x3e,
      0x00,
      0x00,
      0x00,
      0x32,
      0x04,
      0x40,
      0x01,
    };
    pbl_test_assert_mem_eq(msg->attr_list.attributes, expected_attr_data,
                           sizeof(expected_attr_data));
  }
}

PBL_TEST(voice_endpoint, send_session_setup) {
  fake_transport_set_sent_cb(s_transport, prv_test_session_setup_msg);

  AudioTransferInfoSpeex transfer_info = (AudioTransferInfoSpeex){
    .sample_rate = 16000,
    .bit_rate = 12800,
    .frame_size = 320,
    .bitstream_version = 4
  };
  strncat(transfer_info.version, "1.2rc1", sizeof(transfer_info.version));

  s_num_attributes = 1;
  s_session_type = VoiceEndpointSessionTypeDictation;
  s_session_id = 1;
  s_app_initiated = false;
  voice_endpoint_setup_session(VoiceEndpointSessionTypeDictation, s_session_id, &transfer_info,
                               nullptr);
  fake_comm_session_process_send_next();

  s_session_type = VoiceEndpointSessionTypeCommand;
  s_session_id = 2000;
  s_app_initiated = false;
  voice_endpoint_setup_session(VoiceEndpointSessionTypeCommand, s_session_id, &transfer_info,
                               nullptr);
  fake_comm_session_process_send_next();

  s_session_type = VoiceEndpointSessionTypeNLP;
  s_session_id = 2;
  s_app_initiated = false;
  voice_endpoint_setup_session(VoiceEndpointSessionTypeNLP, s_session_id, &transfer_info, nullptr);
  fake_comm_session_process_send_next();
}

PBL_TEST(voice_endpoint, send_session_setup_app_initiated) {
  fake_transport_set_sent_cb(s_transport, prv_test_session_setup_msg);

  AudioTransferInfoSpeex transfer_info = (AudioTransferInfoSpeex){
    .sample_rate = 16000,
    .bit_rate = 12800,
    .frame_size = 320,
    .bitstream_version = 4
  };
  strncat(transfer_info.version, "1.2rc1", sizeof(transfer_info.version));

  s_session_type = VoiceEndpointSessionTypeDictation;
  s_session_id = 2;
  s_num_attributes = 2;
  s_app_initiated = true;
  Uuid app_uuid = {0xa8, 0xc5, 0x63, 0x17, 0xa2, 0x89, 0x46, 0x5c,
                   0xbe, 0xf1, 0x5b, 0x98, 0x0d, 0xfd, 0xb0, 0x8a};
  voice_endpoint_setup_session(VoiceEndpointSessionTypeDictation, s_session_id, &transfer_info,
                               &app_uuid);
  fake_comm_session_process_send_next();
}

PBL_TEST(voice_endpoint, handle_setup_response) {
  uint8_t setup_response[] = {
    0x01,                   // Message ID: Session setup
    0x00, 0x00, 0x00, 0x00, // flags
    0x01,                   // Session type: dictation
    0x00                    // Result: Success
  };
  voice_endpoint_protocol_msg_callback(nullptr, setup_response, sizeof(setup_response));
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(s_session_type, VoiceEndpointSessionTypeDictation);
  pbl_test_assert(!s_app_initiated);

  // Use failure code
  setup_response[6] = VoiceEndpointResultFailServiceUnavailable;
  voice_endpoint_protocol_msg_callback(nullptr, setup_response, sizeof(setup_response));
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailServiceUnavailable);
  pbl_test_assert_eq(s_session_type, VoiceEndpointSessionTypeDictation);
  pbl_test_assert(!s_app_initiated);

  // App initiated failure
  setup_response[1] = 0x01;
  voice_endpoint_protocol_msg_callback(nullptr, setup_response, sizeof(setup_response));
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailServiceUnavailable);
  pbl_test_assert_eq(s_session_type, VoiceEndpointSessionTypeDictation);
  pbl_test_assert(s_app_initiated);

  // App initiated success
  setup_response[6] = VoiceEndpointResultSuccess;
  voice_endpoint_protocol_msg_callback(nullptr, setup_response, sizeof(setup_response));
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(s_session_type, VoiceEndpointSessionTypeDictation);
  pbl_test_assert(s_app_initiated);
}

PBL_TEST(voice_endpoint, handle_dictation_result) {
  uint8_t dictation_result[] = {
    0x02, // Message ID: Dictation result
    0x00,
    0x00,
    0x00,
    0x00, // flags
    0x11,
    0x22, // Audio streaming session ID
    0x00, // Voice session result - success

    0x01, // attribute list - num attributes

    0x02, // attribute type - transcription
    0x2F,
    0x00, // attribute length

    // Transcription
    0x01, // Transcription type
    0x02, // Sentence count

    // Sentence #1
    0x02,
    0x00, // Word count

    // Word #1
    85, // Confidence
    0x05,
    0x00, // Word length
    'H',
    'e',
    'l',
    'l',
    'o',

    // Word #2
    74, // Confidence
    0x08,
    0x00, // Word length
    'c',
    'o',
    'm',
    'p',
    'u',
    't',
    'e',
    'r',

    // Sentence #2
    0x03,
    0x00, // Word count

    // Word #1
    13, // Confidence
    0x04,
    0x00, // Word length
    'h',
    'e',
    'l',
    'l',

    // Word #1
    3, // Confidence
    0x02,
    0x00, // Word length
    'o',
    'h',

    // Word #2
    0, // Confidence
    0x07,
    0x00, // Word length
    'c',
    'o',
    'm',
    'p',
    'u',
    't',
    'a',
  };

  // test valid message
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(s_transcription != nullptr);
  size_t offset = sizeof(VoiceSessionResultMsg) + sizeof(struct pbl_generic_attr);
  pbl_test_assert_mem_eq(s_transcription, &dictation_result[offset],
                         sizeof(dictation_result) - offset);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));

  // test size too small by 1
  s_session_id = 0;
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result) - 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidMessage);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));

  // test size larger than necessary by 1
  s_session_id = 0;
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result) + 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(s_transcription != nullptr);
  pbl_test_assert_mem_eq(s_transcription, &dictation_result[offset],
                         sizeof(dictation_result) - offset);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));

  // test that we can handle a message with an attribute which is not a recognized attribute
  s_session_id = 0;
  s_session_result = VoiceEndpointResultSuccess;
  dictation_result[9] = 99;
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidMessage);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));
  dictation_result[9] = 2;

  // test that we can handle a response with no attributes
  s_session_id = 0;
  dictation_result[8] = 0; // set num attributes field to 0
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(VoiceSessionResultMsg));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidMessage);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));
  dictation_result[8] = 1; // restore transcription type

  // test that we can handle a timeout error from the phone
  s_session_id = 0;
  dictation_result[7] = VoiceEndpointResultFailTimeout; // indicate transcription failure
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(VoiceSessionResultMsg));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailTimeout);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));

  // test that an invalid transcription (an empty word) is reported once, as such
  s_session_id = 0;
  s_num_dictation_results = 0;
  dictation_result[7] = VoiceEndpointResultSuccess;
  dictation_result[17] = 0x00; // length of word #1 of sentence #1
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidRecognizerResponse);
  pbl_test_assert_eq(s_num_dictation_results, 1);
  dictation_result[17] = 0x05;

  // test that we can handle an invalid length message
  s_session_id = 0;
  dictation_result[7] = VoiceEndpointResultFailInvalidMessage; // indicate transcription failure
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result,
                                       sizeof(VoiceSessionResultMsg) - 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_session_id, 0);
  dictation_result[7] = VoiceEndpointResultSuccess; // restore transcription result
}

PBL_TEST(voice_endpoint, handle_dictation_result_empty) {
  uint8_t dictation_result[] = {
    0x02, // Message ID: Dictation result
    0x00,
    0x00,
    0x00,
    0x00, // flags
    0x11,
    0x22, // Audio streaming session ID
    0x00, // Voice session result - success

    0x01, // attribute list - num attributes

    0x02, // attribute type - transcription
    0x04,
    0x00, // attribute length

    // Transcription
    0x01, // Transcription type
    0x01, // Sentence count

    // Sentence #1
    0x00,
    0x00, // Word count
  };

  s_num_dictation_results = 0;
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidRecognizerResponse);
  pbl_test_assert_eq(s_num_dictation_results, 1);

  // no sentence at all
  s_num_dictation_results = 0;
  s_session_id = 0;
  dictation_result[10] = 0x02; // attribute length
  dictation_result[13] = 0x00; // sentence count
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result, sizeof(dictation_result) - 2);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_transcription, nullptr);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidRecognizerResponse);
  pbl_test_assert_eq(s_num_dictation_results, 1);
}

PBL_TEST(voice_endpoint, handle_dictation_result_app_initiated) {
  uint8_t dictation_result_1[] = {
    0x02, // Message ID: Dictation result
    0x01,
    0x00,
    0x00,
    0x00, // flags
    0x11,
    0x22, // Audio streaming session ID
    0x00, // Voice session result - success

    0x02, // attribute list - num attributes

    0x02, // attribute type - transcription
    0x2F,
    0x00, // attribute length

    // Transcription
    0x01, // Transcription type
    0x02, // Sentence count

    // Sentence #1
    0x02,
    0x00, // Word count

    // Word #1
    85, // Confidence
    0x05,
    0x00, // Word length
    'H',
    'e',
    'l',
    'l',
    'o',

    // Word #2
    74, // Confidence
    0x08,
    0x00, // Word length
    'c',
    'o',
    'm',
    'p',
    'u',
    't',
    'e',
    'r',

    // Sentence #2
    0x03,
    0x00, // Word count

    // Word #1
    13, // Confidence
    0x04,
    0x00, // Word length
    'h',
    'e',
    'l',
    'l',

    // Word #1
    3, // Confidence
    0x02,
    0x00, // Word length
    'o',
    'h',

    // Word #2
    0, // Confidence
    0x07,
    0x00, // Word length
    'c',
    'o',
    'm',
    'p',
    'u',
    't',
    'a',

    0x03, // attribute type - App UUID
    0x10,
    0x00, // attribute length

    0xa8,
    0xc5,
    0x63,
    0x17,
    0xa2,
    0x89,
    0x46,
    0x5c,
    0xbe,
    0xf1,
    0x5b,
    0x98,
    0x0d,
    0xfd,
    0xb0,
    0x8a,
  };

  // test valid app-initiated message
  voice_endpoint_protocol_msg_callback(nullptr, dictation_result_1, sizeof(dictation_result_1));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(s_transcription != nullptr);
  size_t offset = sizeof(VoiceSessionResultMsg) + sizeof(struct pbl_generic_attr);
  pbl_test_assert_mem_eq(
      s_transcription, &dictation_result_1[offset],
      sizeof(dictation_result_1) - offset - sizeof(struct pbl_generic_attr) - sizeof(Uuid));
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(s_app_initiated, true);

  offset = sizeof(VoiceSessionResultMsg) + sizeof(struct pbl_generic_attr) + 0x2F +
           sizeof(struct pbl_generic_attr);
  pbl_test_assert_mem_eq(&s_app_uuid, &dictation_result_1[offset], sizeof(Uuid));
}

PBL_TEST(voice_endpoint, handle_dictation_result_short_app_uuid) {
  const uint8_t dictation_result[] = {
    0x02,                   // Message ID: Dictation result
    0x01, 0x00, 0x00, 0x00, // flags: app initiated
    0x11, 0x22,             // Audio streaming session ID
    0x00,                   // Voice session result - success

    0x01, // attribute list - num attributes

    0x03,       // attribute type - App UUID
    0x04, 0x00, // attribute length: too short for a UUID
    0xa8, 0xc5, 0x63, 0x17,
  };

  // Taken as a result without an app UUID, with 4 bytes or none. The message is in a heap block
  // of its exact size, so that a read past it is caught.
  for (size_t uuid_length = 0; uuid_length <= 4; uuid_length += 4) {
    const size_t size = sizeof(dictation_result) - 4 + uuid_length;
    uint8_t *msg = malloc(size);
    memcpy(msg, dictation_result, size);
    msg[10] = uuid_length;
    s_session_result = VoiceEndpointResultSuccess;
    s_app_uuid = UUID_INVALID;
    voice_endpoint_protocol_msg_callback(nullptr, msg, size);
    free(msg);
    pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidMessage);
    pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));
  }
}

PBL_TEST(voice_endpoint, handle_nlp_result) {
  uint8_t nlp_result[] = {
    0x03, // Message ID: NLP result
    0x00,
    0x00,
    0x00,
    0x00, // flags
    0x11,
    0x22, // Audio streaming session ID
    0x00, // Voice session result - success

    // attribute list
    0x02, // num attributes

    0x04, // attribute type - reminder
    0x04,
    0x00, // attribute length
    'P',
    'h',
    'i',
    'l', // No null terminator

    0x05, // attribute type - timestamp
    0x04,
    0x00, // attribute length
    0xE8,
    0x17,
    0x46,
    0x57, // approx May 25, 2016
  };

  // test valid message
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(nlp_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_reminder_str, "Phil");
  pbl_test_assert_eq(s_timestamp, 0x574617E8);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  pbl_test_assert_eq(s_session_id, 0x2211);

  // test non nexistent timestamp msg
  nlp_result[8] = 1;
  s_session_id = 0;
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(nlp_result) - 7);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_str_eq(s_reminder_str, "Phil");
  pbl_test_assert_eq(s_timestamp, 0);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
  nlp_result[8] = 2;

  // test that we can handle a message with an attribute which is not a recognized attribute
  s_session_id = 0;
  s_session_result = VoiceEndpointResultSuccess;
  nlp_result[9] = 99;
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(nlp_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_reminder_str, nullptr);
  pbl_test_assert_eq(s_timestamp, 0);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidMessage);
  nlp_result[9] = 4;

  // test that we can handle a response with no attributes
  s_session_id = 0;
  nlp_result[8] = 0; // set num attributes field to 0
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(VoiceSessionResultMsg));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_reminder_str, nullptr);
  pbl_test_assert_eq(s_timestamp, 0);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailInvalidMessage);
  nlp_result[8] = 2; // restore transcription type

  // test that we can handle a timeout error from the phone
  s_session_id = 0;
  nlp_result[7] = VoiceEndpointResultFailTimeout; // indicate transcription failure
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(VoiceSessionResultMsg));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_ptr_eq(s_reminder_str, nullptr);
  pbl_test_assert_eq(s_timestamp, 0);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultFailTimeout);
  pbl_test_assert_eq(s_app_initiated, false);
  pbl_test_assert_mem_eq(&s_app_uuid, &s_uuid_invalid, sizeof(Uuid));

  // test that we can handle an invalid length message
  s_session_id = 0;
  nlp_result[7] = VoiceEndpointResultFailInvalidMessage; // indicate transcription failure
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(VoiceSessionResultMsg) - 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_session_id, 0);
  nlp_result[7] = VoiceEndpointResultSuccess; // restore transcription result
}

PBL_TEST(voice_endpoint, handle_nlp_result_with_app_id) {
  const uint8_t nlp_result[] = {
    0x03, // Message ID: NLP result
    0x00,
    0x00,
    0x00,
    0x00, // flags
    0x11,
    0x22, // Audio streaming session ID
    0x00, // Voice session result - success

    // attribute list
    0x03, // num attributes

    0x04, // attribute type - reminder
    0x04,
    0x00, // attribute length
    'P',
    'h',
    'i',
    'l', // No null terminator

    0x05, // attribute type - timestamp
    0x04,
    0x00, // attribute length
    0xE8,
    0x17,
    0x46,
    0x57, // approx May 25, 2016

    0x03, // attribute type - App UUID
    0x10,
    0x00, // attribute length

    0xa8,
    0xc5,
    0x63,
    0x17,
    0xa2,
    0x89,
    0x46,
    0x5c,
    0xbe,
    0xf1,
    0x5b,
    0x98,
    0x0d,
    0xfd,
    0xb0,
    0x8a,
  };

  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(nlp_result));
  fake_sys_work_callbacks_invoke_pending();
  // Just make sure we don't crash or do anything weird. We just ignore the app uuid for now
  pbl_test_assert_eq(s_session_result, VoiceEndpointResultSuccess);
}

PBL_TEST(voice_endpoint, handle_service_retry) {
  uint8_t service_retry[] = {
    0x04,                   // Message ID: Service retry
    0x00, 0x00, 0x00, 0x00, // flags
    0x11, 0x22,             // Audio streaming session ID
    0x01,                   // service: offline
  };
  voice_endpoint_protocol_msg_callback(nullptr, service_retry, sizeof(service_retry));
  pbl_test_assert_eq(s_retry_count, 1);
  pbl_test_assert_eq(s_session_id, 0x2211);
  pbl_test_assert_eq(s_retry_service, VoiceEndpointServiceOffline);

  service_retry[7] = 0x00; // service: online
  voice_endpoint_protocol_msg_callback(nullptr, service_retry, sizeof(service_retry));
  pbl_test_assert_eq(s_retry_count, 2);
  pbl_test_assert_eq(s_retry_service, VoiceEndpointServiceOnline);

  // Unknown service: ignored
  service_retry[7] = 0x02;
  s_session_id = 0;
  voice_endpoint_protocol_msg_callback(nullptr, service_retry, sizeof(service_retry));
  pbl_test_assert_eq(s_retry_count, 2);
  pbl_test_assert_eq(s_session_id, 0);

  // Message too short to hold the service: ignored
  voice_endpoint_protocol_msg_callback(nullptr, service_retry, sizeof(service_retry) - 1);
  pbl_test_assert_eq(s_retry_count, 2);
  pbl_test_assert_eq(s_session_id, 0);
}

PBL_TEST(voice_endpoint, handle_nlp_result_time_widths) {
  uint8_t nlp_result[] = {
    0x03, 0x00, 0x00, 0x00, 0x00,                   // Message ID: NLP result, flags
    0x11, 0x22, 0x00,                               // session ID, result - success
    0x02,                                           // num attributes
    0x04, 0x01, 0x00, 'P',                          // reminder
    0x05, 0x08, 0x00,                               // timestamp, 8 bytes
    0x00, 0x19, 0x9e, 0xb0, 0x01, 0x00, 0x00, 0x00, // 2200-01-01
  };
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result, sizeof(nlp_result));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(s_timestamp == 7258118400LL);

  // 32 bits, past 2038: unsigned
  uint8_t nlp_result_32[] = {
    0x03, 0x00, 0x00, 0x00, 0x00, 0x11, 0x22, 0x00, 0x02, 0x04,
    0x01, 0x00, 'P',  0x05, 0x04, 0x00, 0x00, 0x5e, 0xd0, 0xb2, // 3000000000
  };
  voice_endpoint_protocol_msg_callback(nullptr, nlp_result_32, sizeof(nlp_result_32));
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(s_timestamp == 3000000000LL);
}
