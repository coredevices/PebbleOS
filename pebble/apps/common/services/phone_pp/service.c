/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/math.h>
#include <pbl/util/utf8_string.h>

#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>
#include <pebble/services/phone_pp.h>

PBL_LOG_MODULE_DEFINE(service_phone_pp, CONFIG_SERVICE_PHONE_PP_LOG_LEVEL);

#define CALLER_BUFFER_LENGTH 32

static bool s_get_phone_state_enabled;

typedef enum PhoneCallState {
  CallStateIncoming,
  CallStateOutgoing,
  CallStateMissed,
  NumCallStates
} PhoneCallState;

enum PhoneCmd {
  PhoneCmdAnswer = 0x01,
  PhoneCmdHangup = 0x02,
  PhoneCmdGetStateRequest = 0x03,
  PhoneCmdGetStateResponse = 0x83,
  PhoneCmdIncoming = 0x04,
  PhoneCmdOutgoing = 0x05,
  PhoneCmdMissed = 0x06,
  PhoneCmdRing = 0x07,
  PhoneCmdStart = 0x08,
  PhoneCmdEnd = 0x09,
  PhoneCmdCheckHeadset = 0x0a,
  PhoneCmdHeadsetAvailable = 0x8a,
  PhoneCmdGetAudio = 0x0b,
  PhoneCmdUsePhone = 0x0c,
  PhoneCmdUseHeadset = 0x0d,
  PhoneCmdAudio = 0x8b,
};

typedef struct {
  uint32_t cookie;
  char caller_number[CALLER_BUFFER_LENGTH];
  char caller_name[CALLER_BUFFER_LENGTH];
} PebbleCallInfo;

static bool get_call_info_from_msg(const uint8_t *msg, unsigned int length, PebbleCallInfo *info) {
  // Each field is checked to be within the message before it is read
  unsigned int msg_length = sizeof(info->cookie) + 1;
  if (msg_length > length) {
    return false;
  }
  info->cookie = *((uint32_t *)msg);
  msg += 4;

  uint8_t caller_number_size = *msg++;
  msg_length += caller_number_size + 1;
  if (msg_length > length) {
    return false;
  }
  memcpy(&info->caller_number, msg, PBL_MIN(caller_number_size, sizeof(info->caller_number)));
  msg += caller_number_size;

  uint8_t caller_name_size = *msg++;
  msg_length += caller_name_size;
  if (msg_length > length) {
    return false;
  }
  memcpy(&info->caller_name, msg, PBL_MIN(caller_name_size, sizeof(info->caller_name)));

  info->caller_number[CALLER_BUFFER_LENGTH - 1] = '\0';
  info->caller_name[CALLER_BUFFER_LENGTH - 1] = '\0';
  return true;
}

static void prv_put_call_disconnect_event(void) {
  const PebblePhoneEvent e = {
    .type = PhoneEventType_Disconnect,
    .source = PhoneCallSource_PP,
    .call_identifier = 0, // Cookie is not yet implemented / used
  };
  phone_call_service_put_event(&e);
}

static void prv_put_call_end_event(void) {
  const PebblePhoneEvent e = {
    .type = PhoneEventType_End,
    .source = PhoneCallSource_PP,
    .call_identifier = 0, // Cookie is not yet implemented / used
  };
  phone_call_service_put_event(&e);
}

static void prv_send_phone_command_to_handset(uint8_t cmd, uint8_t *data, unsigned length) {
  static uint8_t buffer[5];
  PBL_ASSERTN(length <= sizeof(buffer) - sizeof(cmd));

  *buffer = cmd;
  if (length) {
    memcpy(buffer + sizeof(cmd), data, length);
  }

  // PBL_LOG_DBG("Sending PhoneCmd: %d", cmd);
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (!session) {
    // Looks like we disconnected...
    PBL_LOG_ERR("No struct pbl_pp_session for phone command, ending call");
    prv_put_call_disconnect_event();
  } else {
    pbl_pp_send(session, PBL_PP_ENDPOINT_PHONE, buffer, length + sizeof(cmd),
                PBL_PP_DEFAULT_TIMEOUT_MS);
  }
}

static bool prv_audio_command(uint8_t command, uint32_t token) {
  // Optional hint. Never block pickup or end an ANCS call if the app is unavailable.
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (session) {
    uint8_t msg[5] = {command};
    memcpy(msg + 1, &token, sizeof(token));
    return pbl_pp_send(session, PBL_PP_ENDPOINT_PHONE, msg, sizeof(msg), 0) == 0;
  }
  return false;
}

void pp_check_headset(uint32_t token) {
  prv_audio_command(PhoneCmdCheckHeadset, token);
}

static uint32_t s_audio_token;
static uint32_t s_audio_cookie;
static PhoneAudioRoutes s_routes;
static struct pbl_pp_session *s_audio_session;
static bool s_have_routes;

void pp_request_audio_routes(void) {
  s_have_routes = false;
  s_audio_session = pbl_pp_session_get_system();
  if (!prv_audio_command(PhoneCmdGetAudio, ++s_audio_token)) {
    s_audio_session = nullptr;
  }
}

const PhoneAudioRoutes *pp_audio_routes(void) {
  return s_have_routes && s_audio_session == pbl_pp_session_get_system() ? &s_routes : nullptr;
}

bool pp_select_audio(bool headset) {
  const PhoneAudioRoutes *routes = pp_audio_routes();
  return routes && (!headset || routes->headset[0]) &&
         prv_audio_command(headset ? PhoneCmdUseHeadset : PhoneCmdUsePhone, s_audio_cookie);
}

// The watch token and the phone's call cookie are both opaque four-byte values.
static void prv_audio_report(struct pbl_pp_session *session, const uint8_t *msg, size_t length) {
  if (!session || session != s_audio_session || length < 11 || memcmp(msg + 1, &s_audio_token, 4) ||
      msg[9] > 1 || length != 11u + msg[10] || msg[10] >= sizeof(s_routes.headset) ||
      memchr(msg + 11, 0, msg[10]) || (msg[9] && !msg[10])) {
    return;
  }
  PhoneAudioRoutes routes = {.on_headset = msg[9]};
  memcpy(routes.headset, msg + 11, msg[10]);
  if (!pbl_utf8_is_valid_string(routes.headset)) {
    return;
  }
  memcpy(&s_audio_cookie, msg + 5, 4);
  s_routes = routes;
  s_have_routes = true;
}

void pp_answer_call(uint32_t cookie) {
  prv_send_phone_command_to_handset(PhoneCmdAnswer, (uint8_t *)&cookie, sizeof(cookie));
}

void pp_decline_call(uint32_t cookie) {
  prv_send_phone_command_to_handset(PhoneCmdHangup, (uint8_t *)&cookie, sizeof(cookie));
}

void pp_get_phone_state(void) {
  prv_send_phone_command_to_handset(PhoneCmdGetStateRequest, nullptr, 0);
}

void pp_get_phone_state_set_enabled(bool enabled) {
  s_get_phone_state_enabled = enabled;
}

static bool prv_parse_msg_to_event(const uint8_t *iter, size_t length, PebblePhoneEvent *event_out,
                                   bool is_state_response) {
  if (length == 0) {
    return false;
  }
  uint8_t msg_type = *iter++;
  --length;

  bool did_parse = false;
  PebbleCallInfo call_info;
  call_info = (PebbleCallInfo){};

  PebblePhoneCaller *caller = nullptr;
  PhoneEventType type = ~0;

  switch (msg_type) {
    case PhoneCmdHeadsetAvailable:
      if (is_state_response || length != sizeof(call_info.cookie)) {
        return false;
      }
      memcpy(&call_info.cookie, iter, sizeof(call_info.cookie));
      type = PhoneEventType_HeadsetAvailable;
      did_parse = true;
      break;

    case PhoneCmdIncoming: {
      // Incoming call events from phone state responses only apply to iOS 8 and cause trouble
      if (is_state_response) {
        return false;
      }
      bool result = get_call_info_from_msg(iter, length, &call_info);
      if (!result) {
        PBL_LOG_ERR("Failed to read caller information from 'Incoming' phone event");
        return false;
      }

      type = PhoneEventType_Incoming;
      caller = phone_call_util_create_caller(call_info.caller_number, call_info.caller_name);
      did_parse = true;
      break;
    }

    case PhoneCmdStart: {
      if (length < sizeof(call_info.cookie)) {
        break;
      }
      type = PhoneEventType_Start;
      call_info.cookie = *((uint32_t *)iter);
      did_parse = true;
      break;
    }

    case PhoneCmdEnd: {
      if (length < sizeof(call_info.cookie)) {
        break;
      }
      type = PhoneEventType_End;
      call_info.cookie = *((uint32_t *)iter);
      did_parse = true;
      break;
    }

    case PhoneCmdRing: {
      // We generate rings internally
      // Return here so we don't log / hexdump
      return false;
    }

    case PhoneCmdOutgoing:
      // Return here so we don't log / hexdump
      return false;

    case PhoneCmdMissed:
      // Return here so we don't log / hexdump
      return false;
  }

  if (did_parse) {
    *event_out = (const PebblePhoneEvent){
      .type = type,
      .source = PhoneCallSource_PP,
      .call_identifier = call_info.cookie,
      .caller = caller,
    };
  } else {
    // Try to catch potentially malformed messages.
    PBL_LOG_ERR("Error parsing phone msg");
    PBL_LOG_HEXDUMP_INFO(iter, length);
  }

  return did_parse;
}

static void prv_parse_msg_and_emit_event(const uint8_t *msg, size_t length,
                                         bool is_state_response) {
  PebblePhoneEvent e;
  if (prv_parse_msg_to_event(msg, length, &e, is_state_response)) {
    phone_call_service_put_event(&e);
  }
}

void phone_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *iter,
                                 size_t length) {
  if (!length) {
    return;
  }
  if (iter[0] == PhoneCmdAudio) {
    prv_audio_report(session, iter, length);
    return;
  }
  PBL_LOG_HEXDUMP_DBG(iter, length);

  // Get State Response is basically a list representing the state of current calls. It's
  // conveniently formatted exactly the same as the event messages, so just loop over them and
  // re-use the code that parses these messages:
  if (iter[0] == PhoneCmdGetStateResponse) {
    if (!s_get_phone_state_enabled) {
      return;
    }
    // Eat the command byte:
    --length;
    ++iter;
    uint8_t num_items = 0;
    while (length) {
      // First byte is the length of the item
      uint8_t item_length = *iter++;
      --length;
      ++num_items;
      if (length < item_length) {
        PBL_LOG_ERR("Malformed message");
        break;
      }
      prv_parse_msg_and_emit_event(iter, item_length, true /* is_state_response */);
      iter += item_length;
      length -= item_length;
    }
    if (num_items == 0) {
      // Generate fake call stop if there are no calls, to hide the phone UI in case it's showing
      prv_put_call_end_event();
    }
  } else {
    prv_parse_msg_and_emit_event(iter, length, false /* is_state_response */);
  }
}

#ifdef CONFIG_SERVICE_PHONE_PP_ENDPOINT
PBL_PP_ENDPOINT_DEFINE_MAIN(PBL_PP_ENDPOINT_PHONE, phone_protocol_msg_callback);
#endif
