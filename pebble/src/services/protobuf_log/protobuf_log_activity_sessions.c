/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/fatal.h>

#include <event.pb.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/protobuf_log/protobuf_log_activity_sessions.h>
#include <pebble/services/protobuf_log/protobuf_log_private.h>

// -----------------------------------------------------------------------------------------
// Convert ActivitySessionType to the internal protobuf representation.
static ActivitySessionType prv_proto_type_to_activity_type(ProtobufLogActivityType type) {
  switch (type) {
    case ProtobufLogActivityType_UnknownType:
      return ActivitySessionType_None;
    case ProtobufLogActivityType_Sleep:
      return ActivitySessionType_Sleep;
    case ProtobufLogActivityType_DeepSleep:
      return ActivitySessionType_RestfulSleep;
    case ProtobufLogActivityType_Nap:
      return ActivitySessionType_Nap;
    case ProtobufLogActivityType_DeepNap:
      return ActivitySessionType_RestfulNap;
    case ProtobufLogActivityType_Walk:
      return ActivitySessionType_Walk;
    case ProtobufLogActivityType_Run:
      return ActivitySessionType_Run;
    case ProtobufLogActivityType_Open:
      return ActivitySessionType_Open;
  }
  pbl_panic();
}

// TODO: Also make this exactly to spec
bool protobuf_log_activity_sessions_decode(pebble_pipeline_Event *event_in,
                                           ActivitySession *session_out) {
  pebble_pipeline_ActivitySession *activity = &event_in->activity_session;

  *session_out = (ActivitySession){
    .start_utc = event_in->time_utc,
    .type = prv_proto_type_to_activity_type(activity->type.type.internal_type),
    .length_min = event_in->duration,
    .manual = (activity->start_reason == pebble_pipeline_ActivitySession_StartReason_Manual),
  };

  return true;
}
