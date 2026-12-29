/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/testing.h>

#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/timeline/actions_endpoint.h>
#include <pebble/services/timeline/attributes_actions.h>
#include <pebble/services/timeline/timeline_actions.h>

PBL_LOG_MODULE_DECLARE(service_timeline, CONFIG_SERVICE_TIMELINE_LOG_LEVEL);

typedef enum {
  CommandInvokeAction = 0x02,
  CommandInvokeActionANCSNotif = 0x03,
  CommandDisplayedItem = 0x04,
  CommandPhoneResponse = 0x11,
  CommandPhoneActionResponse = 0x12,
} Command;

typedef enum {
  ResponseACK = 0x00,
  ResponseNACK = 0x01,
  ResponseACKANCSDismiss = 0x0F,
  ResponseNACKContactAmbiguity = 0x10,
  ResponseNACKContactNotFound = 0x11,
  ResponseNACKAddressAmbiguity = 0x12,
  ResponseNACKAddressNotFound = 0x13,
  ResponseNACKGroupSMSNotSupported = 0x14,
  ResponseNACKStartReply = 0x15,
} Response;

typedef struct PBL_PACKED {
  Command command : 8;
  Uuid item_id;
  Response response : 8;
} ResponseHeader;

typedef struct PBL_PACKED {
  ResponseHeader header;
  uint8_t num_attributes;
  uint8_t data[];
} PhoneResponseMsg;

typedef struct PBL_PACKED {
  ResponseHeader header;
  uint8_t num_attributes;
  uint8_t num_actions;
  uint8_t data[];
} PhoneActionResponseMsg;

typedef struct PBL_PACKED {
  Command command : 8;
  Uuid item_id;
  uint8_t action_id;
  uint8_t num_attributes;
  uint8_t data[];
} InvokeActionMsg;

typedef struct {
  size_t length;
  InvokeActionMsg msg;
} InvokeActionMsgCbData;

typedef struct PBL_PACKED {
  Command command : 8;
  Uuid item_id;
} DisplayedItemMsg;

static void prv_action_sys_work_callback(void *data) {
  InvokeActionMsgCbData *action = data;

  pbl_pp_send(pbl_pp_session_get_system(), PBL_PP_ENDPOINT_TIMELINE_ACTION, (uint8_t *)&action->msg,
              action->length, PBL_PP_DEFAULT_TIMEOUT_MS);

  pbl_free(action);
}

static ActionResultType prv_get_action_result_type(ResponseHeader *header) {
  switch (header->response) {
    case ResponseACK:
      return ActionResultTypeSuccess;
    case ResponseNACKContactAmbiguity:
    case ResponseNACKAddressAmbiguity:
      return ActionResultTypeChaining;
    case ResponseNACKStartReply:
      return ActionResultTypeDoResponse;
    case ResponseACKANCSDismiss:
      return ActionResultTypeSuccessANCSDismiss;
    default:
      return ActionResultTypeFailure;
  }
}

static PebbleSysNotificationActionResult *prv_action_result_create_from_serial_data(
    ResponseHeader *header, uint8_t num_attributes, uint8_t num_actions, const uint8_t *data,
    size_t size) {
  size_t string_alloc_size;
  uint8_t attributes_per_action[PBL_MAX(num_actions, 1)];
  bool r = attributes_actions_parse_serial_data(num_attributes, num_actions, data, size,
                                                &string_alloc_size, attributes_per_action);
  if (!r) {
    return nullptr;
  }

  const size_t alloc_size = attributes_actions_get_required_buffer_size(
      num_attributes, num_actions, attributes_per_action, string_alloc_size);

  PebbleSysNotificationActionResult *action_result =
      pbl_zalloc(sizeof(PebbleSysNotificationActionResult) + alloc_size);
  if (!action_result) {
    PBL_LOG_WRN("Failed to allocate memory for action result");
    return nullptr;
  }

  uint8_t *buffer = (uint8_t *)action_result + sizeof(PebbleSysNotificationActionResult);
  uint8_t *const buf_end = buffer + alloc_size;

  action_result->id = header->item_id;
  action_result->type = prv_get_action_result_type(header);

  attributes_actions_init(&action_result->attr_list, &action_result->action_group, &buffer,
                          num_attributes, num_actions, attributes_per_action);

  if (!attributes_actions_deserialize(&action_result->attr_list, &action_result->action_group,
                                      buffer, buf_end, data, size)) {
    goto cleanup;
  }

  return action_result;

cleanup:
  pbl_free(action_result);
  return nullptr;
}

void timeline_action_endpoint_invoke_action(const Uuid *id, TimelineItemActionType type,
                                            uint8_t action_id, const AttributeList *attributes,
                                            bool do_async) {
  size_t attr_data_size =
      (attributes != nullptr) ? attribute_list_get_serialized_size(attributes) : 0;
  InvokeActionMsgCbData *invoke_action_data =
      pbl_zalloc_check(sizeof(InvokeActionMsgCbData) + attr_data_size);

  invoke_action_data->length = sizeof(invoke_action_data->msg) + attr_data_size;
  if (type == TimelineItemActionTypeAncsResponse || type == TimelineItemActionTypeAncsGeneric) {
    invoke_action_data->msg.command = CommandInvokeActionANCSNotif;
  } else {
    invoke_action_data->msg.command = CommandInvokeAction;
  }
  invoke_action_data->msg.action_id = action_id;
  invoke_action_data->msg.item_id = *id;
  if (attributes != nullptr) {
    invoke_action_data->msg.num_attributes = attributes->num_attributes;
    size_t added_data_size = attribute_list_serialize(
        attributes, invoke_action_data->msg.data, invoke_action_data->msg.data + attr_data_size);
    PBL_ASSERTN(added_data_size == attr_data_size);
    if (!pbl_pp_session_has_capability(pbl_pp_session_get_system(), PBL_PP_CAP_TIME64)) {
      // Phones without 64-bit times read 4-byte times
      const uint8_t *src = invoke_action_data->msg.data;
      uint8_t *dst = invoke_action_data->msg.data;
      attribute_list_narrow_serialized_times(&src, src + attr_data_size, &dst,
                                             attributes->num_attributes);
      invoke_action_data->length -= (src - dst);
    }
  } else {
    invoke_action_data->msg.num_attributes = 0;
  }

  char uuid_string[UUID_STRING_BUFFER_LENGTH];
  uuid_to_string(id, uuid_string);
  PBL_LOG_INFO("Send action to phone (Item ID: %s; Action ID: %d)", uuid_string, action_id);

  PBL_LOG_HEXDUMP_DBG((uint8_t *)&invoke_action_data->msg, invoke_action_data->length);

  if (do_async) {
    pbl_sys_work_call(prv_action_sys_work_callback, invoke_action_data);
  } else {
    pbl_pp_send(pbl_pp_session_get_system(), PBL_PP_ENDPOINT_TIMELINE_ACTION,
                (uint8_t *)&invoke_action_data->msg, invoke_action_data->length,
                PBL_PP_DEFAULT_TIMEOUT_MS);
    pbl_free(invoke_action_data);
  }
}

void timeline_action_endpoint_send_displayed_item(const Uuid *id) {
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (!pbl_pp_session_has_capability(session, PBL_PP_CAP_NOTIFICATION_WINDOW_STATE)) {
    return;
  }
  const DisplayedItemMsg msg = {
    .command = CommandDisplayedItem,
    .item_id = id ? *id : UUID_INVALID,
  };
  pbl_pp_send(session, PBL_PP_ENDPOINT_TIMELINE_ACTION, (const uint8_t *)&msg, sizeof(msg),
              PBL_PP_DEFAULT_TIMEOUT_MS);
}

static void timeline_action_endpoint_protocol_msg_callback(struct pbl_pp_session *session,
                                                           const uint8_t *data, size_t length) {
  if (length < sizeof(ResponseHeader)) {
    PBL_LOG_WRN("Invalid phone response message length %d", (int)length);
    return;
  }

  ResponseHeader *header = (ResponseHeader *)data;
  if (header->command != CommandPhoneResponse && header->command != CommandPhoneActionResponse) {
    PBL_LOG_WRN("Invalid command id");
    return;
  }

  if (uuid_is_system(&header->item_id)) {
    PBL_LOG_DBG("Automatic SMS msg response: 0x%02X", header->response);
    return;
  }

  const size_t msg_size = (header->command == CommandPhoneResponse)
                              ? sizeof(PhoneResponseMsg)
                              : sizeof(PhoneActionResponseMsg);
  if (length < msg_size) {
    PBL_LOG_WRN("Invalid phone response message length %d", (int)length);
    return;
  }

  PBL_LOG_DBG("Action Endpoint Response: 0x%02X", header->response);

  PebbleSysNotificationActionResult *action_result = nullptr;

  PBL_LOG_HEXDUMP_DBG(data, length);

  if (header->command == CommandPhoneResponse) {
    PhoneResponseMsg *msg = (PhoneResponseMsg *)data;
    action_result = prv_action_result_create_from_serial_data(
        header, msg->num_attributes, 0, msg->data, length - sizeof(PhoneResponseMsg));
  } else {
    PhoneActionResponseMsg *msg = (PhoneActionResponseMsg *)data;
    action_result = prv_action_result_create_from_serial_data(
        header, msg->num_attributes, msg->num_actions, msg->data,
        (length - sizeof(PhoneActionResponseMsg)));
  }

  if (action_result) {
    // callee will free memory
    notifications_handle_notification_action_result(action_result);
  }
}

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_TIMELINE_ACTION,
                       timeline_action_endpoint_protocol_msg_callback);
