/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/generic_attr.h>
#include <pbl/util/uuid.h>

#include <pebble/services/audio_endpoint.h>
#include <pebble/services/voice/voice.h>
#include <pebble/services/voice_endpoint.h>
#include <pebble/services/voice_endpoint_private.h>
#include <sys/types.h>

#ifdef CONFIG_SERVICE_MIC_STREAM
#include <pebble/services/mic_stream.h>
#endif

PBL_LOG_MODULE_DEFINE(service_voice_endpoint, CONFIG_SERVICE_VOICE_ENDPOINT_LOG_LEVEL);

#define FAST_LINK_TIMEOUT_S 10

#ifdef CONFIG_MIC
static bool prv_handle_result_common(VoiceEndpointResult result, bool app_initiated,
                                     AudioEndpointSessionId session_id,
                                     struct pbl_generic_attr_list *attr_list, size_t attr_list_size,
                                     Uuid **app_uuid_out) {
  struct pbl_generic_attr *uuid_attr =
      pbl_generic_attr_find(attr_list, VEAttributeIdAppUuid, attr_list_size);
  if (uuid_attr && uuid_attr->length != sizeof(Uuid)) {
    // Not a UUID: its users would read past it
    uuid_attr = nullptr;
  }
  if (app_initiated && !uuid_attr) {
    PBL_LOG_WRN(
        "No app UUID found for dictation response from app-initiated "
        "session");
    voice_handle_dictation_result(VoiceEndpointResultFailInvalidMessage, session_id, nullptr,
                                  app_initiated, nullptr);
    return false;
  }

  Uuid *app_uuid = uuid_attr ? (Uuid *)uuid_attr->data : nullptr;

  if (result != VoiceEndpointResultSuccess) {
    voice_handle_dictation_result(result, session_id, nullptr, app_initiated, app_uuid);
    return false;
  }

  if (attr_list->num_attributes == 0) {
    PBL_LOG_WRN("No attributes in message");
    voice_handle_dictation_result(VoiceEndpointResultFailInvalidMessage, session_id, nullptr,
                                  app_initiated, app_uuid);
    return false;
  }

  *app_uuid_out = app_uuid;
  return true;
}

static bool prv_is_empty_transcription(const Transcription *transcription, size_t size) {
  if (size == sizeof(Transcription)) {
    return transcription->sentence_count == 0;
  }
  return (size == sizeof(Transcription) + sizeof(TranscriptionSentence)) &&
         (transcription->sentence_count == 1) && (transcription->sentences[0].word_count == 0);
}

static void prv_handle_dictation_result(VoiceSessionResultMsg *msg, size_t size) {
  const size_t attr_list_size =
      size - sizeof(VoiceSessionResultMsg) + sizeof(struct pbl_generic_attr_list);
  const bool app_initiated = (msg->flags.app_initiated == 1);
  Uuid *app_uuid = nullptr;

  if (!prv_handle_result_common(msg->result, app_initiated, msg->session_id, &msg->attr_list,
                                attr_list_size, &app_uuid)) {
    return;
  }

  struct pbl_generic_attr *transcription_attr =
      pbl_generic_attr_find(&msg->attr_list, VEAttributeIdTranscription, attr_list_size);

  if (!transcription_attr || transcription_attr->length == 0) {
    PBL_LOG_WRN("No transcription attribute found");
    voice_handle_dictation_result(VoiceEndpointResultFailInvalidMessage, msg->session_id, nullptr,
                                  app_initiated, app_uuid);
    return;
  }

  Transcription *transcription = (Transcription *)transcription_attr->data;
  if (prv_is_empty_transcription(transcription, transcription_attr->length)) {
    PBL_LOG_DBG("Empty transcription, no speech recognized");
    voice_handle_dictation_result(VoiceEndpointResultFailInvalidRecognizerResponse, msg->session_id,
                                  nullptr, app_initiated, app_uuid);
    return;
  }

  bool valid = transcription_validate(transcription, transcription_attr->length);

  if (!valid) {
    PBL_LOG_WRN("Unrecognized transcription format received");
    voice_handle_dictation_result(VoiceEndpointResultFailInvalidRecognizerResponse, msg->session_id,
                                  nullptr, app_initiated, app_uuid);
    return;
  }
  voice_handle_dictation_result(msg->result, msg->session_id, transcription, app_initiated,
                                app_uuid);
}

static void prv_handle_nlp_result(VoiceSessionResultMsg *msg, size_t size) {
  const size_t attr_list_size =
      size - sizeof(VoiceSessionResultMsg) + sizeof(struct pbl_generic_attr_list);
  const bool app_initiated = (msg->flags.app_initiated == 1);
  Uuid *app_uuid = nullptr;

  if (!prv_handle_result_common(msg->result, app_initiated, msg->session_id, &msg->attr_list,
                                attr_list_size, &app_uuid)) {
    return;
  }
  if (app_uuid) {
    PBL_LOG_WRN("Got an app UUID in a NLP result msg. Ignoring and continuing");
  }

  // The timestamp attribute is optional
  time_t timestamp = 0;
  struct pbl_generic_attr *timestamp_attr =
      pbl_generic_attr_find(&msg->attr_list, VEAttributeIdTimestamp, attr_list_size);
  if (timestamp_attr && timestamp_attr->length == sizeof(uint32_t)) {
    // Unsigned, until 2106
    uint32_t t32;
    memcpy(&t32, timestamp_attr->data, sizeof(t32));
    timestamp = t32;
  } else if (timestamp_attr && timestamp_attr->length == sizeof(int64_t)) {
    int64_t t64;
    memcpy(&t64, timestamp_attr->data, sizeof(t64));
    timestamp = t64;
  }

  struct pbl_generic_attr *reminder_attr =
      pbl_generic_attr_find(&msg->attr_list, VEAttributeIdReminder, attr_list_size);

  if (!reminder_attr || reminder_attr->length == 0) {
    PBL_LOG_WRN("No reminder attribute found");
    voice_handle_nlp_result(VoiceEndpointResultFailInvalidMessage, msg->session_id, nullptr, 0);
    return;
  }
  char *reminder_str = pbl_zalloc_check(reminder_attr->length + 1);
  memcpy(reminder_str, reminder_attr->data, reminder_attr->length);
  reminder_str[reminder_attr->length] = '\0';

  voice_handle_nlp_result(msg->result, msg->session_id, reminder_str, timestamp);
  pbl_free(reminder_str);
}

static void prv_handle_service_retry(ServiceRetryMsg *msg) {
  if (msg->service >= VoiceEndpointServiceCount) {
    PBL_LOG_WRN("Unknown service %u in service retry message", (unsigned)msg->service);
    return;
  }
  voice_handle_service_retry(msg->session_id, msg->service);
}
#endif

#ifdef CONFIG_MIC
void voice_endpoint_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t size) {
  MsgId msg_id = data[0];
  switch (msg_id) {
    case MsgIdSessionSetup: {
      if (size >= sizeof(SessionSetupResultMsg)) {
        SessionSetupResultMsg *msg = (SessionSetupResultMsg *)data;

        // Validate result enum value to prevent crashes from invalid values
        VoiceEndpointResult result = msg->result;
        if (result > VoiceEndpointResultFailInvalidMessage) {
          PBL_LOG_ERR("Invalid VoiceEndpointResult value: %d, treating as invalid message",
                      (int)result);
          result = VoiceEndpointResultFailInvalidMessage;
        }

        bool app_initiated = (msg->flags.app_initiated == 1);
#ifdef CONFIG_SERVICE_MIC_STREAM
        if (msg->session_type == VoiceEndpointSessionTypeAudioStream) {
          if (size >= sizeof(AudioStreamSetupResultMsg)) {
            const AudioStreamSetupResultMsg *stream_msg = (const AudioStreamSetupResultMsg *)data;
            mic_stream_service_handle_setup_result(stream_msg->session_id, result);
          } else {
            PBL_LOG_WRN("Audio stream setup result without a session id");
          }
          break;
        }
#endif
        voice_handle_session_setup_result(result, msg->session_type, app_initiated);
      } else {
        PBL_LOG_WRN("Invalid size for session setup result message");
      }
      break;
    }
    case MsgIdDictationResult: {
      if (size >= sizeof(VoiceSessionResultMsg)) {
        VoiceSessionResultMsg *msg = (VoiceSessionResultMsg *)data;
        prv_handle_dictation_result(msg, size);
      } else {
        PBL_LOG_WRN("Invalid size for dictation result message %zu", size);
      }
      break;
    }
    case MsgIdNLPResult: {
      if (size >= sizeof(VoiceSessionResultMsg)) {
        VoiceSessionResultMsg *msg = (VoiceSessionResultMsg *)data;
        prv_handle_nlp_result(msg, size);
      } else {
        PBL_LOG_WRN("Invalid size for dictation result message %zu", size);
      }
      break;
    }
    case MsgIdServiceRetry: {
      if (size >= sizeof(ServiceRetryMsg)) {
        ServiceRetryMsg *msg = (ServiceRetryMsg *)data;
        prv_handle_service_retry(msg);
      } else {
        PBL_LOG_WRN("Invalid size for service retry message %zu", size);
      }
      break;
    }
    default:
      // Ignore invalid message ID
      PBL_LOG_WRN("Invalid message ID");
      break;
  }
}

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_VOICE, voice_endpoint_protocol_msg_callback);
#else
void voice_endpoint_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t size) {
}
#endif

void voice_endpoint_set_fast_link(bool fast) {
  static struct pbl_bt_responsiveness_req s_req;

  pbl_pp_session_set_responsiveness(pbl_pp_session_get_system(), &s_req,
                                    fast ? PBL_BT_RESPONSE_TIME_MIN : PBL_BT_RESPONSE_TIME_MAX,
                                    FAST_LINK_TIMEOUT_S);
}

void voice_endpoint_setup_session(VoiceEndpointSessionType session_type,
                                  AudioEndpointSessionId session_id, AudioTransferInfoSpeex *info,
                                  Uuid *app_uuid) {
  struct pbl_pp_session *comm_session = pbl_pp_session_get_system();

  voice_endpoint_set_fast_link(true);

  // We're only sending one attribute now: the speex audio transfer info packet
  size_t size = sizeof(SessionSetupMsg) + sizeof(struct pbl_generic_attr) +
                sizeof(AudioTransferInfoSpeex) +
                (app_uuid ? (sizeof(Uuid) + sizeof(struct pbl_generic_attr)) : 0);
  SessionSetupMsg *msg = pbl_malloc_check(size);
  *msg = (SessionSetupMsg){
    .msg_id = MsgIdSessionSetup,
    .session_type = session_type,
    .session_id = session_id,
    .attr_list.num_attributes = 1,
  };

  // Set the flags after struct initialization because the rest of the fields in the bitfield are
  // left uninitialized if just one is set.
  if (session_type == VoiceEndpointSessionTypeDictation) {
    msg->flags.service_retry_support = 1;
  }

  struct pbl_generic_attr *attr = msg->attr_list.attributes;
  if (app_uuid) {
    msg->flags.app_initiated = 1;

    // we're also sending the app UUID
    msg->attr_list.num_attributes += 1;

    // add app UUID attribute
    attr = pbl_generic_attr_add(attr, VEAttributeIdAppUuid, app_uuid, sizeof(Uuid));
  }

  attr = pbl_generic_attr_add(attr, VEAttributeIdAudioTransferInfoSpeex, info,
                              sizeof(AudioTransferInfoSpeex));

  size_t actual_size = (uint8_t *)attr - (uint8_t *)msg;
  PBL_ASSERTN(actual_size == size);

  pbl_pp_send(comm_session, PBL_PP_ENDPOINT_VOICE, (uint8_t *)msg, size, PBL_PP_DEFAULT_TIMEOUT_MS);
  pbl_free(msg);
}
