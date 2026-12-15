/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/util/circular_buffer.h>

#include <pebble/services/audio_endpoint.h>
#include <pebble/services/audio_endpoint_private.h>

PBL_LOG_MODULE_DEFINE(service_audio_endpoint, CONFIG_SERVICE_AUDIO_ENDPOINT_LOG_LEVEL);

#define FAST_LINK_TIMEOUT_S 10

static struct pbl_bt_responsiveness_req s_response_time_req;

#define ACTIVE_MODE_TIMEOUT      (10000)
#define ACTIVE_MODE_START_BUFFER (100)

#define ACTIVE_MODE_PERIOD_MS    (ACTIVE_MODE_TIMEOUT - ACTIVE_MODE_START_BUFFER)
#define ACTIVE_MODE_PERIOD_TICKS (pbl_ms_to_ticks(ACTIVE_MODE_PERIOD_MS))

static_assert(ACTIVE_MODE_TIMEOUT > ACTIVE_MODE_START_BUFFER,
              "ACTIVE_MODE_TIMEOUT must be greater than ACTIVE_MODE_START_BUFFER");

typedef struct {
  AudioEndpointSessionId id;
  AudioEndpointStopTransferCallback stop_transfer;
  struct pbl_delayed_work active_mode_trigger;
  //! Cleared before canceling the trigger, which re-arms itself.
  bool active_mode_on;
} AudioEndpointSession;

static AudioEndpointSessionId s_session_id = AUDIO_ENDPOINT_SESSION_INVALID_ID;
static void prv_active_mode_timer_cb(struct pbl_work *work);

static AudioEndpointSession s_session = {
  .active_mode_trigger = PBL_DELAYED_WORK_INITIALIZER(prv_active_mode_timer_cb),
};
static uint32_t s_dropped_frames;
static PBL_MUTEX_DEFINE(s_lock);

static bool prv_session_deinit(AudioEndpointSessionId session_id, bool call_stop_handler) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_session.id != session_id) {
    pbl_mutex_unlock(&s_lock);
    return false;
  }

  AudioEndpointStopTransferCallback stop_transfer =
      call_stop_handler ? s_session.stop_transfer : nullptr;

  if (s_session.active_mode_on) {
    s_session.active_mode_on = false;
    pbl_delayed_work_cancel(&s_session.active_mode_trigger);
    struct pbl_pp_session *comm_session = pbl_pp_session_get_system();
    pbl_pp_session_set_responsiveness(comm_session, &s_response_time_req, PBL_BT_RESPONSE_TIME_MAX,
                                      0);
  }

  s_session.id = AUDIO_ENDPOINT_SESSION_INVALID_ID;
  s_session.stop_transfer = nullptr;
  pbl_mutex_unlock(&s_lock);

  // Called unlocked: the handler may take locks held by callers of this module.
  if (stop_transfer) {
    stop_transfer(session_id);
  }

  if (s_dropped_frames > 0) {
    PBL_LOG_WRN("Dropped %" PRIu32 " frames during audio transfer", s_dropped_frames);
  }

  return true;
}

void audio_endpoint_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                          size_t size) {
  MsgId msg_id = data[0];
  if (size >= sizeof(StopTransferMsg) && msg_id == MsgIdStopTransfer) {
    StopTransferMsg *msg = (StopTransferMsg *)data;

    if (!prv_session_deinit(msg->session_id, true /* call_stop_handler */)) {
      PBL_LOG_WRN("Received mismatching session id: %u vs %u", msg->session_id, s_session.id);
    }
  }
}

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_AUDIO, audio_endpoint_protocol_msg_callback);

static void prv_start_active_mode(void *data) {
  struct pbl_pp_session *comm_session = pbl_pp_session_get_system();
  pbl_pp_session_set_responsiveness(comm_session, &s_response_time_req, PBL_BT_RESPONSE_TIME_MIN,
                                    FAST_LINK_TIMEOUT_S);
}

//! Never block on the high priority queue (pbl_pp_session_set_responsiveness() takes locks);
//! defer to SysWorkq.
static void prv_active_mode_timer_cb(struct pbl_work *work) {
  pbl_sys_work_call(prv_start_active_mode, nullptr);

  // pbl_sys_work_call() may wait, so the session may have stopped or restarted by now.
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_session.active_mode_on && !pbl_delayed_work_is_pending(&s_session.active_mode_trigger)) {
    pbl_delayed_work_schedule_next(&s_session.active_mode_trigger, ACTIVE_MODE_PERIOD_TICKS);
  }
  pbl_mutex_unlock(&s_lock);
}

AudioEndpointSessionId audio_endpoint_setup_transfer(
    AudioEndpointStopTransferCallback stop_transfer) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_session.id != AUDIO_ENDPOINT_SESSION_INVALID_ID) {
    pbl_mutex_unlock(&s_lock);
    return AUDIO_ENDPOINT_SESSION_INVALID_ID;
  }

  const AudioEndpointSessionId session_id = ++s_session_id;
  s_session.id = session_id;
  s_session.stop_transfer = stop_transfer;
  s_session.active_mode_on = true;
  s_dropped_frames = 0;

  // restart active mode before it expires, this way it will never be off during the transfer
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_session.active_mode_trigger,
                              PBL_MSEC(ACTIVE_MODE_PERIOD_MS));

  pbl_mutex_unlock(&s_lock);

  prv_start_active_mode(nullptr);

  return session_id;
}

void audio_endpoint_add_frame(AudioEndpointSessionId session_id, uint8_t *frame,
                              uint8_t frame_size) {
  PBL_ASSERTN(session_id != AUDIO_ENDPOINT_SESSION_INVALID_ID);

  if (s_session.id != session_id) {
    return;
  }

  struct pbl_pp_session *comm_session = pbl_pp_session_get_system();
  struct pbl_pp_send_buffer *sb = pbl_pp_send_buffer_begin_bulk(
      comm_session, PBL_PP_ENDPOINT_AUDIO, sizeof(DataTransferMsg) + frame_size + 1,
      0 /* timeout_ms, never block */);
  if (!sb) {
    s_dropped_frames++;
    PBL_LOG_DBG("Dropping a frame...");
    return;
  }

  uint8_t header[sizeof(DataTransferMsg) + sizeof(uint8_t) /* frame_size */];
  DataTransferMsg *msg = (DataTransferMsg *)header;
  *msg = (const DataTransferMsg){
    .msg_id = MsgIdDataTransfer,
    .session_id = session_id,
    .frame_count = 1,
  };
  msg->frames[0] = frame_size;

  pbl_pp_send_buffer_write(sb, header, sizeof(header));
  pbl_pp_send_buffer_write(sb, frame, frame_size);
  pbl_pp_send_buffer_end(sb);
}

void audio_endpoint_cancel_transfer(AudioEndpointSessionId session_id) {
  PBL_ASSERTN(session_id != AUDIO_ENDPOINT_SESSION_INVALID_ID);

  prv_session_deinit(session_id, false /* call_stop_handler */);
}

void audio_endpoint_stop_transfer(AudioEndpointSessionId session_id) {
  PBL_ASSERTN(session_id != AUDIO_ENDPOINT_SESSION_INVALID_ID);

  if (!prv_session_deinit(session_id, false /* call_stop_handler */)) {
    return;
  }

  StopTransferMsg msg = (const StopTransferMsg){
    .msg_id = MsgIdStopTransfer,
    .session_id = session_id,
  };

  pbl_pp_send(pbl_pp_session_get_system(), PBL_PP_ENDPOINT_AUDIO, (const uint8_t *)&msg,
              sizeof(msg), PBL_PP_DEFAULT_TIMEOUT_MS);
}
