/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/attribute_private.h>
#include <pebble/services/timeline/attributes_actions.h>

// Stubs
////////////////////////////////////////////////////////////////

// Setup
////////////////////////////////////////////////////////////////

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

PBL_TEST_SETUP(attribute) {
}

PBL_TEST_TEARDOWN(attribute) {
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(attribute, uint32_list) {
  AttributeList attr_list = {};
  uint8_t metric_buffer[Uint32ListSize(3)];
  Uint32List *metric_values = (Uint32List *)metric_buffer;
  metric_values->num_values = 3;
  metric_values->values[0] = 100;
  metric_values->values[1] = 200;
  metric_values->values[2] = 300;
  attribute_list_add_uint32_list(&attr_list, AttributeIdMetricIcons, metric_values);

  Uint32List *other = attribute_get_uint32_list(&attr_list, AttributeIdMetricIcons);
  for (int i = 0; i < metric_values->num_values; i++) {
    pbl_test_assert_eq(metric_values->values[i], other->values[i]);
  }

  const size_t serialized_size = attribute_list_get_serialized_size(&attr_list);
  pbl_test_assert_eq(serialized_size, 19);
  uint8_t serialized_buffer[serialized_size];
  attribute_list_serialize(&attr_list, serialized_buffer, &serialized_buffer[serialized_size]);

  const size_t buffer_size = attribute_list_get_string_buffer_size(&attr_list);
  uint8_t deserialized_buffer[buffer_size];

  AttributeList attr_list_out = {};
  attribute_list_init_list(attr_list.num_attributes, &attr_list_out);
  const uint8_t *buffer = (uint8_t *)deserialized_buffer;
  const uint8_t *cursor = serialized_buffer;
  attribute_deserialize_list((char **)&buffer, (char *)&deserialized_buffer[buffer_size], &cursor,
                             &serialized_buffer[serialized_size], &attr_list_out);
  other = attribute_get_uint32_list(&attr_list_out, AttributeIdMetricIcons);
  for (int i = 0; i < metric_values->num_values; i++) {
    pbl_test_assert_eq(metric_values->values[i], other->values[i]);
  }
}

static void prv_check_attribute_list_serialize(AttributeList *attr_list_to_serialize,
                                               const uint8_t *expected_attr_list_serialized,
                                               size_t expected_attr_list_serialized_size) {
  uint8_t buffer[expected_attr_list_serialized_size];
  const size_t size = attribute_list_serialize(attr_list_to_serialize, buffer,
                                               buffer + expected_attr_list_serialized_size);
  pbl_test_assert_eq(size, expected_attr_list_serialized_size);
  pbl_test_assert_mem_eq(expected_attr_list_serialized, buffer, expected_attr_list_serialized_size);
}

static void prv_round_trip_time(time_t time, size_t expected_value_len) {
  AttributeList attr_list = {};
  attribute_list_add_time(&attr_list, AttributeIdLastUpdated, time);

  // Serialized as 4 bytes while the time fits, as phones and earlier firmware expect
  const size_t serialized_size = attribute_list_get_serialized_size(&attr_list);
  pbl_test_assert_eq(serialized_size, sizeof(SerializedAttributeHeader) + expected_value_len);
  uint8_t serialized[serialized_size];
  pbl_test_assert_eq(attribute_list_serialize(&attr_list, serialized, &serialized[serialized_size]),
                     serialized_size);
  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(
      attribute_check_serialized_list(serialized, &serialized[serialized_size], 1, has_attribute));

  AttributeList attr_list_out = {};
  attribute_list_init_list(1, &attr_list_out);
  char buffer[8];
  char *buffer_cursor = buffer;
  const uint8_t *cursor = serialized;
  pbl_test_assert(attribute_deserialize_list(&buffer_cursor, &buffer[sizeof(buffer)], &cursor,
                                             &serialized[serialized_size], &attr_list_out));
  pbl_test_assert(attribute_get_time(&attr_list_out, AttributeIdLastUpdated, 0) == time);
  attribute_list_destroy_list(&attr_list_out);
  attribute_list_destroy_list(&attr_list);
}

PBL_TEST(attribute, time) {
  prv_round_trip_time(0, 4);
  prv_round_trip_time(1790870400, 4);
  // Past 2038, still in 32 unsigned bits
  prv_round_trip_time(3000000000LL, 4);
  prv_round_trip_time(UINT32_MAX, 4);
  // Past 2106
  prv_round_trip_time((time_t)UINT32_MAX + 1, 8);
  prv_round_trip_time(5000000000LL, 8);
  // Before 1970
  prv_round_trip_time(-1, 8);
}

PBL_TEST(attribute, time_rejects_other_lengths) {
  uint8_t serialized[sizeof(SerializedAttributeHeader) + 2] = {};
  SerializedAttributeHeader *hdr = (SerializedAttributeHeader *)serialized;
  hdr->id = AttributeIdTimestamp;
  hdr->length = 2;
  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(!attribute_check_serialized_list(serialized, &serialized[sizeof(serialized)], 1,
                                                   has_attribute));
}

PBL_TEST(attribute, time_split) {
  const time_t times[] = {
    0,
    1,
    -1,
    UINT32_MAX,
    (time_t)UINT32_MAX + 1,
    7258118400LL,
    -7258118400LL,
    ATTRIBUTE_TIME_MIN,
    ATTRIBUTE_TIME_MAX
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(times); i++) {
    Attribute attribute = {.id = AttributeIdTimestamp};
    attribute_set_time(&attribute, times[i]);
    pbl_test_assert(attribute_time(&attribute) == times[i]);
    const Attribute initialized = {.id = AttributeIdTimestamp, ATTRIBUTE_TIME(times[i])};
    pbl_test_assert(attribute_time(&initialized) == times[i]);
  }
  // Beyond what it holds, clamped
  Attribute attribute = {.id = AttributeIdTimestamp};
  attribute_set_time(&attribute, INT64_MAX);
  pbl_test_assert(attribute_time(&attribute) == ATTRIBUTE_TIME_MAX);
  attribute_set_time(&attribute, INT64_MIN);
  pbl_test_assert(attribute_time(&attribute) == ATTRIBUTE_TIME_MIN);
}

// Serialized time attribute, as a 32-bit peer expects it
static uint8_t *prv_expect_time32(uint8_t *cursor, AttributeId id, uint32_t time) {
  SerializedAttributeHeader hdr;
  memcpy(&hdr, cursor, sizeof(hdr));
  pbl_test_assert_eq(hdr.id, id);
  pbl_test_assert_eq(hdr.length, sizeof(uint32_t));
  uint32_t value;
  memcpy(&value, cursor + sizeof(hdr), sizeof(value));
  pbl_test_assert_eq(value, time);
  return cursor + sizeof(hdr) + sizeof(value);
}

PBL_TEST(attribute, narrow_serialized_times) {
  Attribute action_attributes[] = {
    {.id = AttributeIdTitle, .cstring = "Snooze"},
    {.id = AttributeIdTimestamp, ATTRIBUTE_TIME(7258118400LL)},
  };
  TimelineItemAction action = {
    .id = 1,
    .type = TimelineItemActionTypeGeneric,
    .attr_list = {
      .num_attributes = PBL_ARRAY_SIZE(action_attributes),
      .attributes = action_attributes
    },
  };
  TimelineItemActionGroup action_group = {.num_actions = 1, .actions = &action};
  Attribute item_attributes[] = {
    {.id = AttributeIdLastUpdated, ATTRIBUTE_TIME(5000000000LL)},
    {.id = AttributeIdTitle, .cstring = "Title"},
    {.id = AttributeIdTimestamp, ATTRIBUTE_TIME(-1)},
    {.id = AttributeIdMuteExpiration, ATTRIBUTE_TIME(100)},
  };
  AttributeList attr_list = {
    .num_attributes = PBL_ARRAY_SIZE(item_attributes),
    .attributes = item_attributes
  };

  const size_t size = attributes_actions_get_serialized_payload_size(&attr_list, &action_group);
  uint8_t buffer[size];
  pbl_test_assert_eq(attributes_actions_serialize_payload(&attr_list, &action_group, buffer, size),
                     size);

  // The three wide times lose 4 bytes each, clamped to 32 unsigned bits
  const size_t narrow_size = attributes_actions_narrow_serialized_times(
      attr_list.num_attributes, action_group.num_actions, buffer, size);
  pbl_test_assert_eq(narrow_size, size - 3 * sizeof(uint32_t));
  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(attribute_check_serialized_list(buffer, buffer + narrow_size,
                                                  attr_list.num_attributes, has_attribute));

  uint8_t *cursor = prv_expect_time32(buffer, AttributeIdLastUpdated, UINT32_MAX);
  cursor += sizeof(SerializedAttributeHeader) + strlen("Title");
  cursor = prv_expect_time32(cursor, AttributeIdTimestamp, 0);
  cursor = prv_expect_time32(cursor, AttributeIdMuteExpiration, 100);
  // Action header, then its attributes
  pbl_test_assert_eq(cursor[2], PBL_ARRAY_SIZE(action_attributes));
  cursor += 3;
  cursor += sizeof(SerializedAttributeHeader) + strlen("Snooze");
  cursor = prv_expect_time32(cursor, AttributeIdTimestamp, UINT32_MAX);
  pbl_test_assert(cursor == buffer + narrow_size);
}

PBL_TEST(attribute, serialize_attr_list) {
  AttributeList attr_list1 = {
    .num_attributes = PBL_ARRAY_SIZE(action1_attributes),
    .attributes = action1_attributes
  };
  AttributeList attr_list2 = {
    .num_attributes = PBL_ARRAY_SIZE(action2_attributes),
    .attributes = action2_attributes
  };
  AttributeList attr_list3 = {
    .num_attributes = PBL_ARRAY_SIZE(attributes),
    .attributes = attributes
  };

  static uint8_t attr_list1_serialized[] = {
    // Action Attributes
    0x01, // Attribute ID - Title
    0x07,
    0x00, // Attribute Length
    // Attribute text:
    'D',
    'i',
    's',
    'm',
    'i',
    's',
    's',
  };

  static uint8_t attr_list2_serialized[] = {
    0x01,       // Attribute 1 ID - Title
    0x04, 0x00, // Attribute 1 Length
    // Attribute text:
    'L', 'i', 'k', 'e',
    0x07,       // Attribute 2 ID - ANCS UID
    0x01, 0x00, // Attribute 2 Length
    // Attribute text: "Test"
    0x01
  };

  static uint8_t attr_list3_serialized[] = {
    // Attribute 1
    0x01, // Attribute ID - Title
    0x11,
    0x00, // Attribute Length
    // Attribute text: "Test Notification"
    0x54,
    0x65,
    0x73,
    0x74,
    0x20,
    0x4e,
    0x6f,
    0x74,
    0x69,
    0x66,
    0x69,
    0x63,
    0x61,
    0x74,
    0x69,
    0x6f,
    0x6e,

    // Attribute 2
    0x02, // Attribute ID - Subtitle
    0x08,
    0x00, // Attribute Length
    // Attribute text: "Subtitle"
    'S',
    'u',
    'b',
    't',
    'i',
    't',
    'l',
    'e',

    // Attribute 3
    0x03, // Attribute ID - Body
    0x3f,
    0x00, // Attribute Length
    // Attribute text: "This is a test notification. Look at it and behold the awesome."
    0x54,
    0x68,
    0x69,
    0x73,
    0x20,
    0x69,
    0x73,
    0x20,
    0x61,
    0x20,
    0x74,
    0x65,
    0x73,
    0x74,
    0x20,
    0x6e,
    0x6f,
    0x74,
    0x69,
    0x66,
    0x69,
    0x63,
    0x61,
    0x74,
    0x69,
    0x6f,
    0x6e,
    0x2e,
    0x20,
    0x4c,
    0x6f,
    0x6f,
    0x6b,
    0x20,
    0x61,
    0x74,
    0x20,
    0x69,
    0x74,
    0x20,
    0x61,
    0x6e,
    0x64,
    0x20,
    0x62,
    0x65,
    0x68,
    0x6f,
    0x6c,
    0x64,
    0x20,
    0x74,
    0x68,
    0x65,
    0x20,
    0x61,
    0x77,
    0x65,
    0x73,
    0x6f,
    0x6d,
    0x65,
    0x2e,
  };

  prv_check_attribute_list_serialize(&attr_list1, attr_list1_serialized,
                                     sizeof(attr_list1_serialized));
  prv_check_attribute_list_serialize(&attr_list2, attr_list2_serialized,
                                     sizeof(attr_list2_serialized));
  prv_check_attribute_list_serialize(&attr_list3, attr_list3_serialized,
                                     sizeof(attr_list3_serialized));
}

PBL_TEST(attribute, attributes_add_to_list) {
  static const uint32_t value_uint32 = 123123423;
  static const uint8_t value_uint8 = 17;

  AttributeList list = {};

  attribute_list_add_cstring(&list, AttributeIdTitle, "Title1");
  pbl_test_assert_str_eq(attribute_get_string(&list, AttributeIdTitle, ""), "Title1");
  pbl_test_assert_eq(list.num_attributes, 1);

  attribute_list_add_cstring(&list, AttributeIdSubtitle, "Subtitle");
  pbl_test_assert_str_eq(attribute_get_string(&list, AttributeIdSubtitle, ""), "Subtitle");
  pbl_test_assert_str_eq(attribute_get_string(&list, AttributeIdTitle, ""), "Title1");
  pbl_test_assert_eq(list.num_attributes, 2);

  attribute_list_add_cstring(&list, AttributeIdTitle, "Title2");
  pbl_test_assert_str_eq(attribute_get_string(&list, AttributeIdTitle, ""), "Title2");
  pbl_test_assert_str_eq(attribute_get_string(&list, AttributeIdSubtitle, ""), "Subtitle");
  pbl_test_assert_eq(list.num_attributes, 2);

  attribute_list_add_uint32(&list, AttributeIdLastUpdated, value_uint32);
  attribute_list_add_uint8(&list, AttributeIdBgColor, value_uint8);
  pbl_test_assert_eq(value_uint32, attribute_get_uint32(&list, AttributeIdLastUpdated, 0));
  pbl_test_assert_eq(value_uint8, attribute_get_uint8(&list, AttributeIdBgColor, 0));
  pbl_test_assert_eq(list.num_attributes, 4);

  attribute_list_destroy_list(&list);
}

PBL_TEST(attribute, attribute_list_copy) {
  AttributeList list = {};
  attribute_list_add_cstring(&list, AttributeIdTitle, "Title");
  attribute_list_add_cstring(&list, AttributeIdSubtitle, "Subtitle");
  attribute_list_add_cstring(&list, AttributeIdBody, "Body");

  // title + subtitle + body + 3 * (attributeid + pointer)
  size_t size_list = attribute_list_get_buffer_size(&list);
  pbl_test_assert_eq(size_list, (5 + 1) + (8 + 1) + (4 + 1) + 3 * sizeof(Attribute));
  uint8_t *buffer = pbl_malloc_check(size_list);
  uint8_t *buffer_orig = buffer;
  AttributeList list2 = {};
  pbl_test_assert(attribute_list_copy(&list2, &list, buffer, buffer + size_list));
  // check that we haven't modified buffer
  pbl_test_assert(buffer == buffer_orig);
  pbl_test_assert_str_eq(attribute_get_string(&list2, AttributeIdTitle, ""), "Title");
  pbl_test_assert_str_eq(attribute_get_string(&list2, AttributeIdSubtitle, ""), "Subtitle");
  pbl_test_assert_str_eq(attribute_get_string(&list2, AttributeIdBody, ""), "Body");

  // check that the pointers have moved
  pbl_test_assert(attribute_get_string(&list2, AttributeIdTitle, "") !=
                  attribute_get_string(&list, AttributeIdTitle, ""));
  pbl_test_assert(attribute_get_string(&list2, AttributeIdSubtitle, "") !=
                  attribute_get_string(&list, AttributeIdSubtitle, ""));
  pbl_test_assert(attribute_get_string(&list2, AttributeIdBody, "") !=
                  attribute_get_string(&list, AttributeIdBody, ""));
  attribute_list_destroy_list(&list);
  pbl_free(buffer);
}

static void prv_check_app_glance_subtitle_in_attribute_list_deserializes(
    const uint8_t *serialized_attribute_list_to_deserialize,
    size_t serialized_attribute_list_to_deserialize_size, uint8_t num_attributes,
    const char *expected_app_glance_subtitle_after_deserializing) {
  // Get the buffer size needed for the attributes we're going to deserialize
  // We don't have a value to check this against but we implicitly check it because if it's
  // incorrect then the overall deserialization will fail
  const uint8_t *end =
      serialized_attribute_list_to_deserialize + serialized_attribute_list_to_deserialize_size;
  const uint8_t *buffer_size_cursor = serialized_attribute_list_to_deserialize;
  const int32_t buffer_size =
      attribute_get_buffer_size_for_serialized_attributes(num_attributes, &buffer_size_cursor, end);

  // Allocate buffers both for the Attribute structs as well as the data they'll hold
  Attribute attribute_buffer[num_attributes];
  char attribute_data_buffer[buffer_size];

  // Setup the arguments for the `attribute_deserialize_list` function
  char *attribute_data_buffer_pointer = attribute_data_buffer;
  AttributeList deserialization_result_attribute_list = (AttributeList){
    .num_attributes = num_attributes,
    .attributes = attribute_buffer,
  };
  const uint8_t *deserialization_cursor = serialized_attribute_list_to_deserialize;

  // Check that the deserialization completes successfully
  pbl_test_assert(attribute_deserialize_list(
      &attribute_data_buffer_pointer, attribute_data_buffer + buffer_size, &deserialization_cursor,
      end, &deserialization_result_attribute_list));
  // Check that the app glance subtitle string we deserialized matches the string we expect
  pbl_test_assert_str_eq(attribute_get_string(&deserialization_result_attribute_list,
                                              AttributeIdSubtitleTemplateString, nullptr),
                         expected_app_glance_subtitle_after_deserializing);
}

PBL_TEST(attribute, app_glance_subtitle_in_attribute_list) {
  Attribute app_glance_subtitle_attributes[] = {
    {.id = AttributeIdSubtitleTemplateString, .cstring = "Your app at a glance!"},
  };
  AttributeList app_glance_subtitle_attribute_list = {
    .num_attributes = PBL_ARRAY_SIZE(app_glance_subtitle_attributes),
    .attributes = app_glance_subtitle_attributes,
  };
  const uint8_t app_glance_subtitle_attribute_list_serialized[] = {
    0x2F, // Attribute ID - App Glance Subtitle
    0x15,
    0x00, // Attribute Length
    // Attribute text:
    'Y',
    'o',
    'u',
    'r',
    ' ',
    'a',
    'p',
    'p',
    ' ',
    'a',
    't',
    ' ',
    'a',
    ' ',
    'g',
    'l',
    'a',
    'n',
    'c',
    'e',
    '!',
  };
  const size_t app_glance_subtitle_attribute_list_serialized_size =
      sizeof(app_glance_subtitle_attribute_list_serialized);

  // Check that serializing the AttributeList matches the serialized byte array above
  prv_check_attribute_list_serialize(&app_glance_subtitle_attribute_list,
                                     app_glance_subtitle_attribute_list_serialized,
                                     app_glance_subtitle_attribute_list_serialized_size);

  // Now let's check that deserializing the serialized byte array above results in the same
  // attributes as the AttributeList above...

  // It's assumed we know the number of attributes in the serialized list, so just copy it from
  // the AttributeList we hope to recreate
  const uint8_t num_attributes = app_glance_subtitle_attribute_list.num_attributes;

  prv_check_app_glance_subtitle_in_attribute_list_deserializes(
      app_glance_subtitle_attribute_list_serialized,
      app_glance_subtitle_attribute_list_serialized_size, num_attributes,
      attribute_get_string(&app_glance_subtitle_attribute_list, AttributeIdSubtitleTemplateString,
                           nullptr));
}

PBL_TEST(attribute, too_long_app_glance_subtitle_in_attribute_list) {
  Attribute app_glance_subtitle_attributes[] = {
    {.id = AttributeIdSubtitleTemplateString,
     .cstring = "This is a really really really really really really really really really "
                "really really really really really really really really really really "
                "long subtitle!"},
  };
  // Check that we're actually using a string longer than the max app glance subtitle length
  pbl_test_assert(strlen(app_glance_subtitle_attributes->cstring) >
                  ATTRIBUTE_APP_GLANCE_SUBTITLE_MAX_LEN);

  AttributeList app_glance_subtitle_attribute_list = {
    .num_attributes = PBL_ARRAY_SIZE(app_glance_subtitle_attributes),
    .attributes = app_glance_subtitle_attributes,
  };
  const uint8_t app_glance_subtitle_attribute_list_serialized[] = {
    0x2F, // Attribute ID - App Glance Subtitle
    0x9D,
    0x00, // Attribute Length
    // Attribute text:
    'T',
    'h',
    'i',
    's',
    ' ',
    'i',
    's',
    ' ',
    'a',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'r',
    'e',
    'a',
    'l',
    'l',
    'y',
    ' ',
    'l',
    'o',
    'n',
    'g',
    ' ',
    's',
    'u',
    'b',
    't',
    'i',
    't',
    'l',
    'e',
    '!',
  };
  const size_t app_glance_subtitle_attribute_list_serialized_size =
      sizeof(app_glance_subtitle_attribute_list_serialized);

  // Check that serializing the AttributeList matches the serialized byte array above
  // Note that serializing an app glance subtitle that is too long doesn't have any effect; we only
  // respect the max length when deserializing it!
  prv_check_attribute_list_serialize(&app_glance_subtitle_attribute_list,
                                     app_glance_subtitle_attribute_list_serialized,
                                     app_glance_subtitle_attribute_list_serialized_size);

  // Now let's check that deserializing the serialized byte array above results in a truncated
  // version of the original string because it's longer than the max length

  // It's assumed we know the number of attributes in the serialized list, so just copy it from
  // the AttributeList we hope to recreate
  const uint8_t num_attributes = app_glance_subtitle_attribute_list.num_attributes;

  prv_check_app_glance_subtitle_in_attribute_list_deserializes(
      app_glance_subtitle_attribute_list_serialized,
      app_glance_subtitle_attribute_list_serialized_size, num_attributes,
      "This is a really really really really really really really really really really really "
      "really really really really really really really really long su");
}

PBL_TEST(attribute, image_aspect_ratio_deserializes) {
  static const uint8_t serialized[] = {
    0x34, // AttributeIdImageAspectRatio
    0x01, 0x00,
    12,   // 4:3
    0x01, // AttributeIdTitle
    0x04, 0x00, 'N', 'e', 'x', 't',
  };
  const uint8_t num_attributes = 2;
  const uint8_t *end = serialized + sizeof(serialized);
  const uint8_t *buffer_size_cursor = serialized;
  const int32_t buffer_size =
      attribute_get_buffer_size_for_serialized_attributes(num_attributes, &buffer_size_cursor, end);

  Attribute attribute_buffer[num_attributes];
  char attribute_data_buffer[buffer_size];
  char *attribute_data_buffer_pointer = attribute_data_buffer;
  AttributeList result = (AttributeList){
    .num_attributes = num_attributes,
    .attributes = attribute_buffer,
  };
  const uint8_t *cursor = serialized;

  pbl_test_assert(attribute_deserialize_list(
      &attribute_data_buffer_pointer, attribute_data_buffer + buffer_size, &cursor, end, &result));
  pbl_test_assert_eq(attribute_get_uint8(&result, AttributeIdImageAspectRatio, 0), 12);
  pbl_test_assert_str_eq(attribute_get_string(&result, AttributeIdTitle, nullptr), "Next");
}

PBL_TEST(attribute, unknown_attribute_id_does_not_overflow) {
  // has_attribute is indexed by attribute id, so an id this firmware doesn't know must not be
  // written into it.
  static const uint8_t serialized[] = {
    NumAttributeIds + 3,
    0x01,
    0x00,
    1,
  };
  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(attribute_check_serialized_list(serialized, serialized + sizeof(serialized), 1,
                                                  has_attribute));
  for (int i = 0; i < NumAttributeIds; i++) {
    pbl_test_assert(!has_attribute[i]);
  }
}

static bool prv_deserialize(const uint8_t *serialized, size_t size, uint8_t num_attributes,
                            Attribute *attribute_buffer, char *data_buffer, size_t data_size,
                            AttributeList *result) {
  const uint8_t *cursor = serialized;
  *result = (AttributeList){
    .num_attributes = num_attributes,
    .attributes = attribute_buffer,
  };
  return attribute_deserialize_list(&data_buffer, data_buffer + data_size, &cursor,
                                    serialized + size, result);
}

PBL_TEST(attribute, unknown_attribute_id_is_skipped) {
  static const uint8_t serialized[] = {
    0x01, // AttributeIdTitle
    0x05, 0x00, 'T', 'i', 't', 'l', 'e', NumAttributeIds + 3, 0x03, 0x00, 0xAA, 0xBB, 0xCC,
    0x02, // AttributeIdSubtitle
    0x03, 0x00, 'S', 'u', 'b',
  };
  const uint8_t num_attributes = 3;
  const uint8_t *end = serialized + sizeof(serialized);
  const uint8_t *buffer_size_cursor = serialized;
  const int32_t buffer_size =
      attribute_get_buffer_size_for_serialized_attributes(num_attributes, &buffer_size_cursor, end);
  pbl_test_assert(buffer_size > 0);
  pbl_test_assert(buffer_size_cursor == end);

  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(attribute_check_serialized_list(serialized, end, num_attributes, has_attribute));
  pbl_test_assert(has_attribute[AttributeIdTitle]);
  pbl_test_assert(has_attribute[AttributeIdSubtitle]);

  Attribute attribute_buffer[num_attributes];
  char data_buffer[buffer_size];
  AttributeList result;
  pbl_test_assert(prv_deserialize(serialized, sizeof(serialized), num_attributes, attribute_buffer,
                                  data_buffer, buffer_size, &result));
  pbl_test_assert_eq(result.num_attributes, 2);
  pbl_test_assert_str_eq(attribute_get_string(&result, AttributeIdTitle, nullptr), "Title");
  pbl_test_assert_str_eq(attribute_get_string(&result, AttributeIdSubtitle, nullptr), "Sub");
}

PBL_TEST(attribute, truncated_unknown_attribute_is_rejected) {
  static const uint8_t serialized[] = {
    0x01, // AttributeIdTitle
    0x02, 0x00, 'O', 'k', NumAttributeIds + 3, 0x08, 0x00, 0xAA, 0xBB,
  };
  const uint8_t num_attributes = 2;
  const uint8_t *end = serialized + sizeof(serialized);
  const uint8_t *buffer_size_cursor = serialized;
  pbl_test_assert(attribute_get_buffer_size_for_serialized_attributes(
                      num_attributes, &buffer_size_cursor, end) < 0);

  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(!attribute_check_serialized_list(serialized, end, num_attributes, has_attribute));

  Attribute attribute_buffer[num_attributes];
  char data_buffer[16];
  AttributeList result;
  pbl_test_assert(!(prv_deserialize(serialized, sizeof(serialized), num_attributes,
                                    attribute_buffer, data_buffer, sizeof(data_buffer), &result)));
}

PBL_TEST(attribute, truncated_header_is_rejected) {
  static const uint8_t serialized[] = {
    0x01, // AttributeIdTitle
    0x02,
  };
  const uint8_t *end = serialized + sizeof(serialized);
  const uint8_t *buffer_size_cursor = serialized;
  pbl_test_assert(attribute_get_buffer_size_for_serialized_attributes(1, &buffer_size_cursor, end) <
                  0);

  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(!attribute_check_serialized_list(serialized, end, 1, has_attribute));
}

PBL_TEST(attribute, unknown_attribute_keeps_actions) {
  static const uint8_t serialized[] = {
    NumAttributeIds + 3,
    0x02,
    0x00,
    0xAA,
    0xBB,
    0x01, // AttributeIdTitle
    0x03,
    0x00,
    'P',
    'i',
    'n',
    // Action: id, type, num_attributes
    0x07,
    0x02,
    0x02,
    NumAttributeIds + 4,
    0x01,
    0x00,
    0xCC,
    0x01, // AttributeIdTitle
    0x02,
    0x00,
    'G',
    'o',
  };
  const uint8_t num_attributes = 2;
  const uint8_t num_actions = 1;
  uint8_t attributes_per_action[num_actions];
  size_t string_alloc_size;
  pbl_test_assert(attributes_actions_parse_serial_data(num_attributes, num_actions, serialized,
                                                       sizeof(serialized), &string_alloc_size,
                                                       attributes_per_action));

  const size_t buffer_size = attributes_actions_get_required_buffer_size(
      num_attributes, num_actions, attributes_per_action, string_alloc_size);
  uint8_t *buffer = pbl_zalloc(buffer_size);
  uint8_t *const buffer_end = buffer + buffer_size;
  uint8_t *cursor = buffer;
  AttributeList attr_list;
  TimelineItemActionGroup action_group;
  attributes_actions_init(&attr_list, &action_group, &cursor, num_attributes, num_actions,
                          attributes_per_action);
  pbl_test_assert(attributes_actions_deserialize(&attr_list, &action_group, cursor, buffer_end,
                                                 serialized, sizeof(serialized)));

  pbl_test_assert_eq(attr_list.num_attributes, 1);
  pbl_test_assert_str_eq(attribute_get_string(&attr_list, AttributeIdTitle, nullptr), "Pin");
  pbl_test_assert_eq(action_group.num_actions, 1);
  pbl_test_assert_eq(action_group.actions[0].id, 0x07);
  pbl_test_assert_eq(action_group.actions[0].attr_list.num_attributes, 1);
  pbl_test_assert_str_eq(
      attribute_get_string(&action_group.actions[0].attr_list, AttributeIdTitle, nullptr), "Go");
  pbl_free(buffer);
}

PBL_TEST(attribute, weather_pin_kind_deserializes) {
  static const uint8_t serialized[] = {
    0x01, // AttributeIdTitle
    0x06, 0x00, 'S', 'u', 'n', 's', 'e', 't',
    0x35, // AttributeIdWeatherPinKind
    0x01, 0x00, 2,
  };
  const uint8_t num_attributes = 2;
  const uint8_t *end = serialized + sizeof(serialized);
  bool has_attribute[NumAttributeIds] = {};
  pbl_test_assert(attribute_check_serialized_list(serialized, end, num_attributes, has_attribute));
  pbl_test_assert(has_attribute[AttributeIdWeatherPinKind]);

  Attribute attribute_buffer[num_attributes];
  char data_buffer[16];
  AttributeList result;
  pbl_test_assert(prv_deserialize(serialized, sizeof(serialized), num_attributes, attribute_buffer,
                                  data_buffer, sizeof(data_buffer), &result));
  pbl_test_assert_eq(result.num_attributes, 2);
  pbl_test_assert_eq(attribute_get_uint8(&result, AttributeIdWeatherPinKind, 0), 2);
}

PBL_TEST(attribute, chat_uuid_round_trip) {
  uint8_t input[19] = {AttributeIdChatId, 16, 0, 1, [18] = 0xfe};
  Attribute attr;
  AttributeList list;
  char bytes[16];
  pbl_test_assert(prv_deserialize(input, sizeof(input), 1, &attr, bytes, sizeof(bytes), &list));
  uint8_t encoded[19];
  pbl_test_assert_eq(attribute_list_serialize(&list, encoded, encoded + sizeof(encoded)),
                     sizeof(input));
  pbl_test_assert(!memcmp(input, encoded, sizeof(input)));
  input[1] = 15;
  pbl_test_assert(!prv_deserialize(input, sizeof(input), 1, &attr, bytes, sizeof(bytes), &list));
}
