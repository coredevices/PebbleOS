/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/services/timeline/item.h>

// Stubs
////////////////////////////////////
#include <fake_rtc.h>

static uint8_t s_payload_complete[] = {
  // Attribute 1
  0x01,       // Attribute ID - Title
  0x11, 0x00, // Attribute Length
  // Attribute text: "Test Notification"
  0x54, 0x65, 0x73, 0x74, 0x20, 0x4e, 0x6f, 0x74, 0x69, 0x66, 0x69, 0x63, 0x61, 0x74, 0x69, 0x6f,
  0x6e,

  // Attribute 2
  0x02,       // Attribute ID - Subtitle
  0x08, 0x00, // Attribute Length
  // Attribute text: "Subtitle"
  'S', 'u', 'b', 't', 'i', 't', 'l', 'e',

  // Attribute 3
  0x03,       // Attribute ID - Body
  0x3f, 0x00, // Attribute Length
  // Attribute text: "This is a test notification. Look at it and behold the awesome."
  0x54, 0x68, 0x69, 0x73, 0x20, 0x69, 0x73, 0x20, 0x61, 0x20, 0x74, 0x65, 0x73, 0x74, 0x20, 0x6e,
  0x6f, 0x74, 0x69, 0x66, 0x69, 0x63, 0x61, 0x74, 0x69, 0x6f, 0x6e, 0x2e, 0x20, 0x4c, 0x6f, 0x6f,
  0x6b, 0x20, 0x61, 0x74, 0x20, 0x69, 0x74, 0x20, 0x61, 0x6e, 0x64, 0x20, 0x62, 0x65, 0x68, 0x6f,
  0x6c, 0x64, 0x20, 0x74, 0x68, 0x65, 0x20, 0x61, 0x77, 0x65, 0x73, 0x6f, 0x6d, 0x65, 0x2e,

  // Action 1
  0x00, // Action ID
  0x02, // Action Type - Pebble Protocol
  0x01, // Number of action attributes
  // Action Attributes
  0x01,       // Attribute ID - Title
  0x07, 0x00, // Attribute Length
  // Attribute text:
  'D', 'i', 's', 'm', 'i', 's', 's',

  // Action 2
  0x01, // Action ID
  0x02, // Action Type - Pebble Protocol
  0x02, // Number of action attributes
  // Action Attributes
  0x01,       // Attribute 1 ID - Title
  0x04, 0x00, // Attribute 1 Length
  // Attribute text:
  'L', 'i', 'k', 'e',
  0x07,       // Attribute 2 ID - ANCS UID
  0x01, 0x00, // Attribute 2 Length
  // Attribute text: "Test"
  0x01
};

PBL_TEST_SETUP(timeline_item) {
}

PBL_TEST_TEARDOWN(timeline_item) {
}

static const uint8_t s_serialized_attribute_list[] = {
  0x01, // Attribute 1 ID - Title
  0x04,
  0x00, // Attribute 1 Length
  // Attribute text:
  'L',
  'i',
  'k',
  'e',
  0x02, // Attribute 1 ID - Title
  0x03,
  0x00, // Attribute 1 Length
  // Attribute text:
  'e',
  'y',
  'e',
};

static const uint8_t s_invalid_serialized_attribute_list[] = {
  0x01, // Attribute 1 ID - Title
  0x04,
  0x00, // Attribute 1 Length
  // Attribute text:
  'L',
  'i',
  'k',
  'e',
  0x08, // Attribute 2 ID - String list
  0x4e,
  0x00, // Attribute 2 length
  // Attribute content
  0x74,
  0x65,
  0x73,
  0x74,
  0x00,
  0xd0,
  0x94,
  0xd0,
  0xb0,
  0x00,
  0xd0,
  0x9d,
  0xd0,
  0xb5,
  0xd1,
  0x82,
  0x00,
  0xd0,
  0x9e,
  0xd0,
  0x9a,
  0x00,
  0xd0,
  0xa5,
  0xd0,
  0xb0,
  0x2d,
  0xd1,
  0x85,
  0xd0,
  0xb0,
  0x00,
  0xd0,
  0xa1,
  0xd0,
  0xbf,
  0xd0,
  0xb0,
  0xd1,
  0x81,
  0xd0,
  0xb8,
  0xd0,
  0xb1,
  0xd0,
  0xbe,
  0x00,
  0xd0,
  0xa5,
  0xd0,
  0xbe,
  0xd1,
  0x80,
  0xd0,
  0xbe,
  0xd1,
  0x88,
  0xd0,
  0xbe,
  0x00,
  0xd0,
  0x9e,
  0xd1,
  0x82,
  0xd0,
  0xbb,
  0xd0,
  0xb8,
  0xd1,
  0x87,
  0xd0,
  0xbd,
  0xd0,
  0xbe,
  0x00,
  0xd0,
  0xa1,
  0xd0,
  0xba,
  0xd0,
  0xbe,
  0xd1,
  0x80,
  0xd0,
  0xbe,
  0x20,
  0xd0,
  0xb1,
  0xd1,
  0x83,
  0xd0,
  0xb4,
  0xd1,
};

PBL_TEST(timeline_item, get_serialized_attributes_length) {
  const uint8_t *cursor = s_serialized_attribute_list;
  int32_t result = attribute_get_buffer_size_for_serialized_attributes(
      2, &cursor, s_serialized_attribute_list + sizeof(s_serialized_attribute_list));
  pbl_test_assert(result == 9);

  cursor = s_invalid_serialized_attribute_list;
  result = attribute_get_buffer_size_for_serialized_attributes(
      3, &cursor,
      (uint8_t *)s_invalid_serialized_attribute_list + sizeof(s_invalid_serialized_attribute_list));
  pbl_test_assert(result < 0);
}

PBL_TEST(timeline_item, deserialize_payload) {
  size_t buf_size = 18 + 9 + 64 + 8 + 5 + 5;
  char *buffer;
  TimelineItem *item = timeline_item_create(3, 2, (uint8_t[]){1, 2}, buf_size, (uint8_t **)&buffer);
  timeline_item_deserialize_payload(item, buffer, buf_size, s_payload_complete,
                                    sizeof(s_payload_complete));
  pbl_test_assert_eq(item->attr_list.num_attributes, 3);
  pbl_test_assert_eq(item->attr_list.attributes[0].id, AttributeIdTitle);
  pbl_test_assert_str_eq(item->attr_list.attributes[0].cstring, "Test Notification");
  pbl_test_assert_eq(item->attr_list.attributes[1].id, AttributeIdSubtitle);
  pbl_test_assert_str_eq(item->attr_list.attributes[1].cstring, "Subtitle");
  pbl_test_assert_eq(item->attr_list.attributes[2].id, AttributeIdBody);
  pbl_test_assert_str_eq(item->attr_list.attributes[2].cstring,
                         "This is a test notification. "
                         "Look at it and behold the awesome.");
  pbl_test_assert_eq(item->action_group.num_actions, 2);
  pbl_test_assert_eq(item->action_group.actions[0].id, 0);
  pbl_test_assert_eq(item->action_group.actions[0].type, TimelineItemActionTypeGeneric);
  pbl_test_assert_eq(item->action_group.actions[0].attr_list.num_attributes, 1);
  pbl_test_assert_eq(item->action_group.actions[0].attr_list.attributes[0].id, AttributeIdTitle);
  pbl_test_assert_str_eq(item->action_group.actions[0].attr_list.attributes[0].cstring, "Dismiss");
  pbl_test_assert_eq(item->action_group.actions[1].id, 1);
  pbl_test_assert_eq(item->action_group.actions[1].type, TimelineItemActionTypeGeneric);
  pbl_test_assert_eq(item->action_group.actions[1].attr_list.num_attributes, 2);
  pbl_test_assert_eq(item->action_group.actions[1].attr_list.attributes[0].id, AttributeIdTitle);
  pbl_test_assert_str_eq(item->action_group.actions[1].attr_list.attributes[0].cstring, "Like");
  pbl_test_assert_eq(item->action_group.actions[1].attr_list.attributes[1].id,
                     AttributeIdAncsAction);
  pbl_test_assert_eq(item->action_group.actions[1].attr_list.attributes[1].uint8, 1);
  timeline_item_destroy(item);
}

static Attribute action1_attributes[] = {
  {.id = AttributeIdTitle, .cstring = "Dismiss"},
};

static Attribute action2_attributes[] = {
  {.id = AttributeIdTitle, .cstring = "Like"}, {.id = AttributeIdAncsAction, .int8 = 1}
};

static Attribute attributes[] = {
  {.id = AttributeIdTitle, .cstring = "Test Notification"},
  {.id = AttributeIdSubtitle, .cstring = "Subtitle"},
  {.id = AttributeIdBody,
   .cstring = "This is a test notification. "
              "Look at it and behold the awesome."},
};

static TimelineItemAction actions[] = {
  {.id = 0,
   .type = TimelineItemActionTypeGeneric,
   .attr_list =
       {.num_attributes = PBL_ARRAY_SIZE(action1_attributes), .attributes = action1_attributes}},
  {.id = 1,
   .type = TimelineItemActionTypeGeneric,
   .attr_list = {
     .num_attributes = PBL_ARRAY_SIZE(action2_attributes), .attributes = action2_attributes
   }},
};

PBL_TEST(timeline_item, serialize_payload) {
  TimelineItem item = {
    .attr_list.num_attributes = PBL_ARRAY_SIZE(attributes),
    .attr_list.attributes = attributes,
    .action_group.num_actions = PBL_ARRAY_SIZE(actions),
    .action_group.actions = actions,
  };

  uint8_t *buffer = malloc(sizeof(s_payload_complete));
  timeline_item_serialize_payload(&item, buffer, sizeof(s_payload_complete));
  pbl_test_assert(memcmp(buffer, s_payload_complete, sizeof(s_payload_complete)) == 0);
}

PBL_TEST(timeline_item, string_list) {
  struct pbl_string_list *list = malloc(20);
  memset(list, 0, 20);
  // no data
  list->serialized_byte_length = 0;
  pbl_test_assert_eq(0, pbl_string_list_count(list));

  list->serialized_byte_length = 3;
  // 4 empty strings
  pbl_test_assert_eq(4, pbl_string_list_count(list));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 1));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 2));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 3));

  // non-null-terminated string is treated as one string - this is the standard case
  // please note that the string will only be terminated if there's another \0 following
  // when deserializing the data, the deserializer will append the needed \0
  list->serialized_byte_length = 3;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = 'c'; // end of data
  list->data[3] = 'd';
  list->data[4] = '\0';
  pbl_test_assert_eq(1, pbl_string_list_count(list));
  pbl_test_assert_str_eq("abcd", pbl_string_list_get_at(list, 0));

  // 1 string (null terminated) => 2 strings, last is empty
  list->serialized_byte_length = 3;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = '\0'; // end of data
  list->data[3] = '\0';
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 1));

  // 2 strings (non-null terminated) - this is the standard case
  list->serialized_byte_length = 4;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = '\0';
  list->data[3] = 'c'; // end of data
  list->data[4] = '\0';
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("c", pbl_string_list_get_at(list, 1));

  // 3 strings (last two are is empty)
  list->serialized_byte_length = 4;
  list->data[0] = 'a';
  list->data[1] = 'b';
  list->data[2] = '\0';
  list->data[3] = '\0'; // end of data
  list->data[4] = '\0';
  pbl_test_assert_eq(3, pbl_string_list_count(list));
  pbl_test_assert_str_eq("ab", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 1));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 2));
  pbl_test_assert_str_eq(nullptr, pbl_string_list_get_at(list, 3));

  // 4 strings (first and last two are empty)
  list->serialized_byte_length = 4;
  list->data[0] = '\0';
  list->data[1] = 'b';
  list->data[2] = '\0';
  list->data[3] = '\0'; // end of data
  list->data[4] = '\0';
  pbl_test_assert_eq(4, pbl_string_list_count(list));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("b", pbl_string_list_get_at(list, 1));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 2));
  pbl_test_assert_str_eq("", pbl_string_list_get_at(list, 3));

  // 2 strings (last is not terminated and will fall through) will return 2 strings
  // when deserializing, the deserializer puts a \0 at the end
  // this case demonstrates the problem with incorrectly initialized data
  list->serialized_byte_length = 3;
  list->data[0] = 'a';
  list->data[1] = '\0';
  list->data[2] = 'b'; // end of data
  list->data[3] = 'c';
  list->data[4] = '\0';
  pbl_test_assert_eq(2, pbl_string_list_count(list));
  pbl_test_assert_str_eq("a", pbl_string_list_get_at(list, 0));
  pbl_test_assert_str_eq("bc", pbl_string_list_get_at(list, 1));
}

static TimelineItemAction s_basic_action_list[] = {
  {.id = 0, .type = TimelineItemActionTypeGeneric},
  {.id = 1, .type = TimelineItemActionTypeHttp},
  {.id = 2, .type = TimelineItemActionTypeOpenPin},
};

PBL_TEST(timeline_item, find_action_with_id) {
  // Make sure we're resilient to NULL items
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(nullptr, 0), nullptr);

  // Make sure we can handle timeline items with no actions
  TimelineItem item = {};
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(&item, 0), nullptr);

  // Make sure we actually find the items we're looking for
  item.action_group.num_actions = PBL_ARRAY_SIZE(s_basic_action_list);
  item.action_group.actions = s_basic_action_list;
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(&item, 0), &s_basic_action_list[0]);
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(&item, 1), &s_basic_action_list[1]);
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(&item, 2), &s_basic_action_list[2]);
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(&item, 3), nullptr);

  item.header.id = UUID_INVALID;
  pbl_test_assert_ptr_eq(timeline_item_find_action_with_id(&item, 0), nullptr);
}

PBL_TEST(timeline_item, find_action_by_type) {
  // Make sure we're resilient to NULL items
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(nullptr, TimelineItemActionTypeGeneric),
                         nullptr);

  // Make sure we can handle timeline items with no actions
  TimelineItem item = {};
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(&item, TimelineItemActionTypeGeneric),
                         nullptr);

  // Make sure we actually find the items we're looking for
  item.action_group.num_actions = PBL_ARRAY_SIZE(s_basic_action_list);
  item.action_group.actions = s_basic_action_list;
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(&item, TimelineItemActionTypeGeneric),
                         &s_basic_action_list[0]);
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(&item, TimelineItemActionTypeHttp),
                         &s_basic_action_list[1]);
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(&item, TimelineItemActionTypeOpenPin),
                         &s_basic_action_list[2]);
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(&item, TimelineItemActionTypeRemove),
                         nullptr);

  item.header.id = UUID_INVALID;
  pbl_test_assert_ptr_eq(timeline_item_find_action_by_type(&item, 0), nullptr);
}

PBL_TEST(timeline_item, find_dismiss_action) {
  // Make sure we're resilient to NULL items
  pbl_test_assert_ptr_eq(timeline_item_find_dismiss_action(nullptr), nullptr);

  // Make sure we can handle timeline items with no actions
  TimelineItem item = {};
  pbl_test_assert_ptr_eq(timeline_item_find_dismiss_action(&item), nullptr);

  // Copy the action list since it's easiest to just modify it
  TimelineItemAction *action_list = malloc(sizeof(s_basic_action_list));
  memcpy(action_list, s_basic_action_list, sizeof(s_basic_action_list));
  item.action_group.num_actions = PBL_ARRAY_SIZE(s_basic_action_list);
  item.action_group.actions = action_list;

  // Make sure we don't return anything if the action doesn't exist
  pbl_test_assert_ptr_eq(timeline_item_find_dismiss_action(&item), nullptr);

  // Make sure we find both dismiss and ancs negative actions
  action_list[1].type = TimelineItemActionTypeDismiss;
  pbl_test_assert_ptr_eq(timeline_item_find_dismiss_action(&item), &action_list[1]);

  action_list[1].type = TimelineItemActionTypeAncsNegative;
  pbl_test_assert_ptr_eq(timeline_item_find_dismiss_action(&item), &action_list[1]);

  item.header.id = UUID_INVALID;
  pbl_test_assert_ptr_eq(timeline_item_find_dismiss_action(&item), nullptr);
  free(action_list);
}

PBL_TEST(timeline_item, find_reply_action) {
  // Make sure we're resilient to NULL items
  pbl_test_assert_ptr_eq(timeline_item_find_reply_action(nullptr), nullptr);

  // Make sure we can handle timeline items with no actions
  TimelineItem item = {};
  pbl_test_assert_ptr_eq(timeline_item_find_reply_action(&item), nullptr);

  // Copy the action list since it's easiest to just modify it
  TimelineItemAction *action_list = malloc(sizeof(s_basic_action_list));
  memcpy(action_list, s_basic_action_list, sizeof(s_basic_action_list));
  item.action_group.num_actions = PBL_ARRAY_SIZE(s_basic_action_list);
  item.action_group.actions = action_list;

  // Make sure we don't return anything if the action doesn't exist
  pbl_test_assert_ptr_eq(timeline_item_find_reply_action(&item), nullptr);

  // Make sure we find both response and ancs response actions
  action_list[1].type = TimelineItemActionTypeResponse;
  pbl_test_assert_ptr_eq(timeline_item_find_reply_action(&item), &action_list[1]);

  action_list[1].type = TimelineItemActionTypeAncsResponse;
  pbl_test_assert_ptr_eq(timeline_item_find_reply_action(&item), &action_list[1]);

  item.header.id = UUID_INVALID;
  pbl_test_assert_ptr_eq(timeline_item_find_reply_action(&item), nullptr);
  free(action_list);
}
