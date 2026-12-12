/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notification_storage_private.h>
#include <pebble/services/phone_call_util.h>

// Stubs
////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>

extern void notification_storage_reset(void);

static bool s_dismissal_sync;

bool alerts_preferences_get_notification_dismissal_sync(void) {
  return s_dismissal_sync;
}

typedef void (*pbl_work_call_fn_t)(void *data);

static Attribute action1_attributes[] = {
  {.id = AttributeIdTitle, .cstring = "Dismiss"},
};

static Attribute action2_attributes[] = {
  {.id = AttributeIdTitle, .cstring = "Archive"},
};

static struct pbl_string_list string_list = {
  .serialized_byte_length = 3,
  .data = "A\0B",
};

static Attribute action3_attributes[] = {
  {.id = AttributeIdAncsAction, .int8 = 1},
  {
    .id = AttributeIdCannedResponses,
    .string_list = &string_list,
  },
};

static TimelineItemAction actions[] = {
  {.id = 0,
   .type = TimelineItemActionTypeResponse,
   .attr_list =
       {.num_attributes = PBL_ARRAY_SIZE(action1_attributes), .attributes = action1_attributes}},
  {.id = 1,
   .type = TimelineItemActionTypeResponse,
   .attr_list =
       {.num_attributes = PBL_ARRAY_SIZE(action2_attributes), .attributes = action2_attributes}},
  {.id = 2,
   .type = TimelineItemActionTypeResponse,
   .attr_list = {
     .num_attributes = PBL_ARRAY_SIZE(action3_attributes), .attributes = action3_attributes
   }},
};

static Attribute attributes[] = {
  {.id = AttributeIdTitle, .cstring = "Sender"},
  {.id = AttributeIdBody, .cstring = "Message"},
  {.id = AttributeIdSubtitle, .cstring = "Subject"},
};

bool pbl_sys_work_call(pbl_work_call_fn_t cb, void *data) {
  return true;
}

PebblePhoneCaller *phone_call_util_create_caller(const char *number, const char *name) {
  return nullptr;
}

// Setup
////////////////////////////////////

PBL_TEST_SETUP(notification_storage) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  notification_storage_reset();
  s_dismissal_sync = false;
}

PBL_TEST_TEARDOWN(notification_storage) {
}

static void compare_attr_list(AttributeList a, AttributeList b) {
  pbl_test_assert_eq(a.num_attributes, b.num_attributes);
  for (int i = 0; i < a.num_attributes; i++) {
    pbl_test_assert_eq(a.attributes[i].id, b.attributes[i].id);
    switch (a.attributes[i].id) {
      case AttributeIdTitle:
      case AttributeIdSubtitle:
      case AttributeIdBody:
        pbl_test_assert_str_eq(a.attributes[i].cstring, b.attributes[i].cstring);
        break;
      case AttributeIdAncsAction:
        pbl_test_assert_eq(a.attributes[i].int8, b.attributes[i].int8);
        break;
      case AttributeIdCannedResponses: {
        struct pbl_string_list *list_a = a.attributes[i].string_list;
        struct pbl_string_list *list_b = b.attributes[i].string_list;
        pbl_test_assert_eq(list_a->serialized_byte_length, list_b->serialized_byte_length);
        pbl_test_assert_eq(pbl_string_list_count(list_a), pbl_string_list_count(list_b));
        uint32_t count = pbl_string_list_count(list_a);
        for (uint32_t idx = 0; i < count; i++) {
          pbl_test_assert_str_eq(pbl_string_list_get_at(list_a, idx),
                                 pbl_string_list_get_at(list_b, idx));
        }
        break;
      }

      default:
        pbl_test_assert(false);
        break;
    }
  }
}

static void compare_notifications(TimelineItem *a, TimelineItem *b) {
  pbl_test_assert(uuid_equal(&a->header.id, &b->header.id));
  pbl_test_assert_eq(a->header.ancs_uid, b->header.ancs_uid);
  pbl_test_assert_eq(a->header.status, b->header.status);
  pbl_test_assert_eq(a->header.timestamp, b->header.timestamp);
  pbl_test_assert_eq(a->header.layout, b->header.layout);
  compare_attr_list(a->attr_list, b->attr_list);
  pbl_test_assert_eq(a->action_group.num_actions, b->action_group.num_actions);
  for (int i = 0; i < a->action_group.num_actions; i++) {
    pbl_test_assert_eq(a->action_group.actions[i].id, b->action_group.actions[i].id);
    pbl_test_assert_eq(a->action_group.actions[i].type, b->action_group.actions[i].type);
    compare_attr_list(a->action_group.actions[i].attr_list, b->action_group.actions[i].attr_list);
  }
}

typedef struct {
  Uuid older_id;
  Uuid recent_id;
  const char *expected_title;
  uint8_t header_count;
  uint8_t item_count;
} NotificationItemsIteratorContext;

static char s_title_buffer[ATTRIBUTE_TITLE_MAX_LEN + 1];
static char s_sender_buffer[ATTRIBUTE_TITLE_MAX_LEN + 1];
static Attribute s_string_attributes[] = {
  {.id = AttributeIdTitle, .cstring = s_title_buffer},
  {.id = AttributeIdSender, .cstring = s_sender_buffer},
};
static AttributeList s_string_attr_list = {
  .num_attributes = PBL_ARRAY_SIZE(s_string_attributes),
  .attributes = s_string_attributes,
};

static bool prv_items_iterator_callback(void *data, const CommonTimelineItemHeader *header,
                                        const TimelineItem *item) {
  NotificationItemsIteratorContext *context = data;
  if (item) {
    context->item_count++;
    pbl_test_assert(uuid_equal(&item->header.id, &context->recent_id));
    pbl_test_assert_str_eq(attribute_get_string(&item->attr_list, AttributeIdTitle, nullptr),
                           context->expected_title);
    pbl_test_assert_str_eq(attribute_get_string(&item->attr_list, AttributeIdSender, nullptr), "");
    pbl_test_assert(attribute_get_string(&item->attr_list, AttributeIdBody, nullptr) == nullptr);
  } else {
    context->header_count++;
    pbl_test_assert(uuid_equal(&header->id, &context->older_id));
  }
  return true;
}

typedef struct {
  Uuid expected_ids[2];
  uint8_t item_count;
} RecoveringNotificationItemsIteratorContext;

static bool prv_recovering_items_iterator_callback(void *data,
                                                   const CommonTimelineItemHeader *header,
                                                   const TimelineItem *item) {
  RecoveringNotificationItemsIteratorContext *context = data;
  pbl_test_assert(item);
  pbl_test_assert(context->item_count < PBL_ARRAY_SIZE(context->expected_ids));
  pbl_test_assert(uuid_equal(&item->header.id, &context->expected_ids[context->item_count]));
  context->item_count++;
  return true;
}

// Tests
////////////////////////////////////
PBL_TEST(notification_storage, basic) {
  Uuid id = {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e,
             0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22, 0xb4};
  TimelineItem e = {
    .header =
        {
          .id = id,
          .status = 0,
          .layout = LayoutIdGeneric,
          .type = TimelineItemTypeNotification,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  notification_storage_store(&e);

  TimelineItem r;
  pbl_test_assert(notification_storage_get(&id, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&id, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  Uuid invalid_uuid;
  uuid_generate(&invalid_uuid);
  pbl_test_assert(!notification_storage_get(&invalid_uuid, &r));
}

PBL_TEST(notification_storage, count_excludes_removed_notifications) {
  TimelineItem first = {
    .header = {
      .id = UuidMake(1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
      .type = TimelineItemTypeNotification,
      .layout = LayoutIdGeneric,
    },
  };
  TimelineItem second = first;
  second.header.id = UuidMake(2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

  pbl_test_assert_eq(notification_storage_get_count(), 0);
  notification_storage_store(&first);
  notification_storage_store(&second);
  pbl_test_assert_eq(notification_storage_get_count(), 2);

  notification_storage_remove(&first.header.id);
  pbl_test_assert_eq(notification_storage_get_count(), 1);
}

PBL_TEST(notification_storage, count_skips_hidden_notifications) {
  TimelineItem unread = {
    .header = {
      .id = UuidMake(1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
      .type = TimelineItemTypeNotification,
      .layout = LayoutIdGeneric,
    },
  };
  TimelineItem dismissed = unread;
  dismissed.header.id = UuidMake(2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  TimelineItem actioned = unread;
  actioned.header.id = UuidMake(3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

  notification_storage_store(&unread);
  notification_storage_store(&dismissed);
  notification_storage_store(&actioned);
  notification_storage_set_status(&dismissed.header.id, TimelineItemStatusDismissed);
  notification_storage_set_status(&actioned.header.id, TimelineItemStatusActioned);

  // Without dismissal sync the Notifications app shows acted-on notifications too
  s_dismissal_sync = false;
  pbl_test_assert_eq(notification_storage_get_count(), 3);

  s_dismissal_sync = true;
  pbl_test_assert_eq(notification_storage_get_count(), 1);
}

PBL_TEST(notification_storage, iterate_strings_after_skips_old_and_deleted_payloads) {
  TimelineItem older = {
    .header =
        {
          .id = UuidMake(1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
          .timestamp = 100,
          .type = TimelineItemTypeNotification,
          .layout = LayoutIdGeneric,
        },
    .attr_list = {
      .num_attributes = PBL_ARRAY_SIZE(attributes),
      .attributes = attributes,
    },
  };
  TimelineItem recent = older;
  recent.header.id = UuidMake(2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  recent.header.timestamp = 200;
  TimelineItem deleted = older;
  deleted.header.id = UuidMake(3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  deleted.header.timestamp = 300;

  notification_storage_store(&older);
  notification_storage_store(&recent);
  notification_storage_store(&deleted);
  notification_storage_remove(&deleted.header.id);

  NotificationItemsIteratorContext context = {
    .older_id = older.header.id,
    .recent_id = recent.header.id,
    .expected_title = "Sender",
  };
  notification_storage_iterate_strings_after(200, &s_string_attr_list, sizeof(s_title_buffer),
                                             prv_items_iterator_callback, &context);

  pbl_test_assert_eq(context.header_count, 1);
  pbl_test_assert_eq(context.item_count, 1);

  context.header_count = 0;
  context.item_count = 0;
  context.expected_title = "Sen";
  notification_storage_iterate_strings_after(200, &s_string_attr_list, 4,
                                             prv_items_iterator_callback, &context);

  pbl_test_assert_eq(context.header_count, 1);
  pbl_test_assert_eq(context.item_count, 1);
}

PBL_TEST(notification_storage, iterate_strings_after_skips_corrupt_record) {
  TimelineItem first = {
    .header =
        {
          .id = UuidMake(1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
          .timestamp = 100,
          .type = TimelineItemTypeNotification,
          .layout = LayoutIdGeneric,
        },
    .attr_list = {
      .num_attributes = PBL_ARRAY_SIZE(attributes),
      .attributes = attributes,
    },
  };
  TimelineItem corrupt = first;
  corrupt.header.id = UuidMake(2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  corrupt.header.timestamp = 200;
  corrupt.header.status = 0xC0;
  TimelineItem last = first;
  last.header.id = UuidMake(3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  last.header.timestamp = 300;

  notification_storage_store(&first);
  notification_storage_store(&corrupt);
  notification_storage_store(&last);

  RecoveringNotificationItemsIteratorContext context = {
    .expected_ids = {first.header.id, last.header.id},
  };
  notification_storage_iterate_strings_after(0, &s_string_attr_list, sizeof(s_title_buffer),
                                             prv_recovering_items_iterator_callback, &context);

  pbl_test_assert_eq(context.item_count, PBL_ARRAY_SIZE(context.expected_ids));
}

PBL_TEST(notification_storage, multiple) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  Uuid i2;
  uuid_generate(&i2);
  TimelineItem e2 = {
    .header =
        {
          .id = i2,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda6,
        },
    .attr_list =
        {
          .num_attributes = 2,
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = 1,
      .actions = &actions[2],
    }
  };

  Uuid i3;
  uuid_generate(&i3);
  TimelineItem e3 = {
    .header =
        {
          .id = i3,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda7,
        },
    .attr_list =
        {
          .num_attributes = 1,
          .attributes = &attributes[2],
        },
    .action_group = {
      .num_actions = 2,
      .actions = actions,
    }
  };

  notification_storage_store(&e1);

  TimelineItem r;
  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);

  notification_storage_store(&e2);
  notification_storage_store(&e3);

  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&i2, &r));
  compare_notifications(&e2, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&i3, &r));
  compare_notifications(&e3, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);
}

PBL_TEST(notification_storage, remove_single) {
  Uuid i;
  uuid_generate(&i);
  TimelineItem e = {
    .header =
        {
          .id = i,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  notification_storage_store(&e);

  TimelineItem r;
  pbl_test_assert(notification_storage_get(&i, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  notification_storage_remove(&i);
  pbl_test_assert(!notification_storage_get(&i, &r));
}

PBL_TEST(notification_storage, exists_matches_deleted) {
  Uuid i;
  uuid_generate(&i);
  TimelineItem e = {
    .header =
        {
          .id = i,
          .type = TimelineItemTypeNotification,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list = {
      .num_attributes = PBL_ARRAY_SIZE(attributes),
      .attributes = attributes,
    },
  };

  notification_storage_store(&e);
  notification_storage_remove(&i);

  uint8_t status;
  pbl_test_assert(notification_storage_notification_exists(&i));
  pbl_test_assert(!notification_storage_get_status(&i, &status));
  pbl_test_assert_eq(notification_storage_get_len(&i), 0);

  notification_storage_set_status(&i, TimelineItemStatusActioned);
  TimelineItem r;
  pbl_test_assert(!notification_storage_get(&i, &r));
  pbl_test_assert(!notification_storage_get_status(&i, &status));
}

PBL_TEST(notification_storage, set_actioned_flag) {
  Uuid i;
  uuid_generate(&i);
  TimelineItem e = {
    .header =
        {
          .id = i,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  notification_storage_store(&e);

  TimelineItem r;
  pbl_test_assert(notification_storage_get(&i, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  notification_storage_set_status(&i, TimelineItemStatusActioned);
  pbl_test_assert(notification_storage_get(&i, &r));
  pbl_test_assert(uuid_equal(&e.header.id, &r.header.id));
  pbl_test_assert_eq(e.header.ancs_uid, r.header.ancs_uid);
  pbl_test_assert_eq(TimelineItemStatusActioned, r.header.status);
  pbl_test_assert_eq(e.header.timestamp, r.header.timestamp);
  pbl_test_assert_eq(e.header.layout, r.header.layout);
  compare_attr_list(e.attr_list, r.attr_list);
}

PBL_TEST(notification_storage, remove_multiple_first) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  Uuid i2;
  uuid_generate(&i2);
  TimelineItem e2 = {
    .header =
        {
          .id = i2,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda6,
        },
    .attr_list =
        {
          .num_attributes = 2,
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = 1,
      .actions = &actions[2],
    }
  };

  notification_storage_store(&e1);
  notification_storage_store(&e2);

  notification_storage_remove(&i1);

  TimelineItem r;
  pbl_test_assert(!notification_storage_get(&i1, &r));

  pbl_test_assert(notification_storage_get(&i2, &r));
  compare_notifications(&e2, &r);
  free(r.allocated_buffer);
}

PBL_TEST(notification_storage, remove_add) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  Uuid i2;
  uuid_generate(&i2);
  TimelineItem e2 = {
    .header =
        {
          .id = i2,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda6,
        },
    .attr_list =
        {
          .num_attributes = 2,
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = 1,
      .actions = &actions[2],
    }
  };

  Uuid i3;
  uuid_generate(&i3);
  TimelineItem e3 = {
    .header =
        {
          .id = i3,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda7,
        },
    .attr_list =
        {
          .num_attributes = 1,
          .attributes = &attributes[2],
        },
    .action_group = {
      .num_actions = 2,
      .actions = actions,
    }
  };

  notification_storage_store(&e1);
  notification_storage_store(&e2);

  notification_storage_remove(&i2);

  TimelineItem r;
  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);

  pbl_test_assert(!notification_storage_get(&i2, &r));

  notification_storage_store(&e3);

  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);

  pbl_test_assert(!notification_storage_get(&i2, &r));

  pbl_test_assert(notification_storage_get(&i3, &r));
  compare_notifications(&e3, &r);
  free(r.allocated_buffer);

  e2.header.timestamp = e3.header.timestamp + 1;
  notification_storage_store(&e2);

  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&i2, &r));
  compare_notifications(&e2, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&i3, &r));
  compare_notifications(&e3, &r);
  free(r.allocated_buffer);
}

PBL_TEST(notification_storage, remove_add_compress) {
  time_t timestamp = 0x10000000;
  TimelineItem e = {
    .header =
        {
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  const size_t notif_size =
      sizeof(SerializedTimelineItemHeader) + timeline_item_get_serialized_payload_size(&e);
  const size_t file_size = NOTIFICATION_STORAGE_FILE_SIZE;
  const size_t count = file_size / notif_size;
  Uuid uuids[count];

  int i;
  for (i = 0; i < count; i++) {
    uuid_generate(&uuids[i]);
    e.header.id = uuids[i];
    e.header.timestamp = timestamp + i;
    notification_storage_store(&e);
  }
  TimelineItem r;
  pbl_test_assert(notification_storage_get(&uuids[0], &r));
  e.header.id = uuids[0];
  e.header.timestamp = timestamp;
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  pbl_test_assert(notification_storage_get(&uuids[i - 1], &r));
  e.header.id = uuids[i - 1];
  e.header.timestamp = timestamp + i - 1;
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  // Storage is now full and none have been removed.
  // As more space is needed, blocks of 4k are freed up
  Uuid uuid;
  uuid_generate(&uuid);
  e.header.id = uuid;
  e.header.timestamp = timestamp + i;
  notification_storage_store(&e);
  pbl_test_assert(notification_storage_get(&uuid, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  const size_t block_size = file_size / 4;
  int erase_count = PBL_DIV_ROUND_UP(block_size, notif_size);
  int j;
  for (j = 0; j < erase_count; j++) {
    e.header.id = uuids[j];
    e.header.timestamp = timestamp + j;
    pbl_test_assert(!notification_storage_get(&uuids[j], &r));
  }
  e.header.id = uuids[j];
  e.header.timestamp = timestamp + j;
  pbl_test_assert(notification_storage_get(&uuids[j], &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  // Fill up storage again
  for (++i; i < count + erase_count; i++) {
    e.header.id = uuids[i % count];
    e.header.timestamp = timestamp + i;
    notification_storage_store(&e);
    pbl_test_assert(notification_storage_get(&uuids[i % count], &r));
    compare_notifications(&e, &r);
    free(r.allocated_buffer);
  }

  // Check that no notifications have been deleted
  e.header.id = uuids[j];
  e.header.timestamp = timestamp + j;
  pbl_test_assert(notification_storage_get(&uuids[j], &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  // Free up enough space for one notification by removing one
  notification_storage_remove(&uuids[i / 2]);
  e.header.id = uuids[i / 2];
  e.header.timestamp = timestamp + i / 2;
  pbl_test_assert(!notification_storage_get(&uuids[i / 2], &r));

  // Add another notification. Compression should take place without freeing up a 4k block
  uuid_generate(&uuid);
  e.header.id = uuid;
  e.header.timestamp = timestamp + i;
  notification_storage_store(&e);
  pbl_test_assert(notification_storage_get(&uuid, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  // Ensure that compression does not remove old notifications
  e.header.id = uuids[j];
  e.header.timestamp = timestamp + j;
  pbl_test_assert(notification_storage_get(&uuids[j], &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  // Add another notification. Compression should free up another 4k block
  e.header.id = uuid;
  e.header.timestamp = timestamp + i;
  notification_storage_store(&e);
  pbl_test_assert(notification_storage_get(&uuid, &r));
  compare_notifications(&e, &r);
  free(r.allocated_buffer);

  // Check that an expected number of notifications were removed
  erase_count += j;
  for (; j < erase_count; j++) {
    e.header.id = uuids[j];
    e.header.timestamp = timestamp + j;
    pbl_test_assert(!notification_storage_get(&uuids[j], &r));
  }
}

PBL_TEST(notification_storage, find_ancs_id) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  Uuid i2;
  uuid_generate(&i2);
  TimelineItem e2 = {
    .header =
        {
          .id = i2,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 1,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda6,
        },
    .attr_list =
        {
          .num_attributes = 2,
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = 1,
      .actions = &actions[2],
    }
  };

  Uuid i3;
  uuid_generate(&i3);
  TimelineItem e3 = {
    .header =
        {
          .id = i3,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 84,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda7,
        },
    .attr_list =
        {
          .num_attributes = 1,
          .attributes = &attributes[2],
        },
    .action_group = {
      .num_actions = 2,
      .actions = actions,
    }
  };

  notification_storage_store(&e1);
  notification_storage_store(&e2);
  notification_storage_store(&e3);

  Uuid u;
  pbl_test_assert(notification_storage_find_ancs_notification_id(0, &u));
  pbl_test_assert(uuid_equal(&u, &e1.header.id));
  pbl_test_assert(notification_storage_find_ancs_notification_id(1, &u));
  pbl_test_assert(uuid_equal(&u, &e2.header.id));
  pbl_test_assert(notification_storage_find_ancs_notification_id(84, &u));
  pbl_test_assert(uuid_equal(&u, &e3.header.id));

  // Add a new notification with the same ANCS UID as an existing notification to make sure we
  // return the new notification instead of the old one
  TimelineItem e4 = e3;
  uuid_generate(&e4.header.id);
  notification_storage_store(&e4);
  pbl_test_assert(notification_storage_find_ancs_notification_id(84, &u));
  pbl_test_assert(uuid_equal(&u, &e4.header.id));
}

PBL_TEST(notification_storage, find_by_timestamp) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  Uuid i2;
  uuid_generate(&i2);
  TimelineItem e2 = {
    .header =
        {
          .id = i2,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 1,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda6,
        },
    .attr_list =
        {
          .num_attributes = 2,
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = 1,
      .actions = &actions[2],
    }
  };

  Uuid i3;
  uuid_generate(&i3);
  TimelineItem e3 = {
    .header =
        {
          .id = i3,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 84,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda7,
        },
    .attr_list =
        {
          .num_attributes = 1,
          .attributes = &attributes[2],
        },
    .action_group = {
      .num_actions = 2,
      .actions = actions,
    }
  };

  notification_storage_store(&e1);
  notification_storage_store(&e2);
  notification_storage_store(&e3);

  TimelineItem test = e1;
  test.header.id = UUID_INVALID;
  test.header.ancs_uid = 51;

  CommonTimelineItemHeader h;
  pbl_test_assert(notification_storage_find_ancs_notification_by_timestamp(&test, &h));
  pbl_test_assert_mem_eq(&e1.header, &h, sizeof(CommonTimelineItemHeader));

  test.action_group.num_actions = 2;
  pbl_test_assert(!notification_storage_find_ancs_notification_by_timestamp(&test, &h));

  test = e2;
  test.header.id = UUID_INVALID;
  pbl_test_assert(notification_storage_find_ancs_notification_by_timestamp(&test, &h));
  pbl_test_assert_mem_eq(&e2.header, &h, sizeof(CommonTimelineItemHeader));

  test = e3;
  test.header.id = UUID_INVALID;
  pbl_test_assert(notification_storage_find_ancs_notification_by_timestamp(&test, &h));
  pbl_test_assert_mem_eq(&e3.header, &h, sizeof(CommonTimelineItemHeader));

  notification_storage_remove(&i2);
  test = e2;
  test.header.id = UUID_INVALID;
  pbl_test_assert(!notification_storage_find_ancs_notification_by_timestamp(&test, &h));

  test = e3;
  test.header.id = UUID_INVALID;
  pbl_test_assert(notification_storage_find_ancs_notification_by_timestamp(&test, &h));
  pbl_test_assert_mem_eq(&e3.header, &h, sizeof(CommonTimelineItemHeader));
}

PBL_TEST(notification_storage, should_detect_corruption) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = TimelineItemStatusRead,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  notification_storage_store(&e1);
  TimelineItem r;
  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&r, &e1);

  TimelineItem e2 = e1;
  Uuid i2;
  uuid_generate(&i2);
  e2.header.id = i2;
  e2.header.status = 0xC0;
  notification_storage_store(&e2);
  pbl_test_assert(!notification_storage_get(&i2, &r));

  TimelineItem e3 = e1;
  Uuid i3;
  uuid_generate(&i3);
  e3.header.id = i3;
  e3.header.type = TimelineItemTypeOutOfRange;
  notification_storage_store(&e3);
  pbl_test_assert(!notification_storage_get(&i3, &r));

  Uuid i4;
  uuid_generate(&i4);
  TimelineItem e4 = e1;
  e4.header.id = i4;
  e4.header.layout = NumLayoutIds;
  notification_storage_store(&e4);
  pbl_test_assert(!notification_storage_get(&i4, &r));
}

static void prv_rewrite_bump_timestamp_callback(TimelineItem *notification,
                                                SerializedTimelineItemHeader *header, void *data) {
  int *count = data;
  (*count)++;
  header->common.timestamp += 42;
  notification->header.timestamp = header->common.timestamp;
}

PBL_TEST(notification_storage, rewrite_skips_deleted) {
  Uuid i1;
  uuid_generate(&i1);
  TimelineItem e1 = {
    .header =
        {
          .id = i1,
          .type = TimelineItemTypeNotification,
          .status = 0,
          .ancs_uid = 0,
          .layout = LayoutIdGeneric,
          .timestamp = 0x53f0dda5,
        },
    .attr_list =
        {
          .num_attributes = PBL_ARRAY_SIZE(attributes),
          .attributes = attributes,
        },
    .action_group = {
      .num_actions = PBL_ARRAY_SIZE(actions),
      .actions = actions,
    }
  };

  TimelineItem e2 = e1;
  Uuid i2;
  uuid_generate(&i2);
  e2.header.id = i2;

  TimelineItem e3 = e1;
  Uuid i3;
  uuid_generate(&i3);
  e3.header.id = i3;

  notification_storage_store(&e1);
  notification_storage_store(&e2);
  notification_storage_store(&e3);

  // Delete the middle notification; the rewrite must skip it and still visit e3
  notification_storage_remove(&i2);

  int count = 0;
  notification_storage_rewrite(prv_rewrite_bump_timestamp_callback, &count);
  pbl_test_assert_eq(count, 2);

  TimelineItem r;
  e1.header.timestamp += 42;
  pbl_test_assert(notification_storage_get(&i1, &r));
  compare_notifications(&e1, &r);
  free(r.allocated_buffer);

  pbl_test_assert(!notification_storage_get(&i2, &r));

  e3.header.timestamp += 42;
  pbl_test_assert(notification_storage_get(&i3, &r));
  compare_notifications(&e3, &r);
  free(r.allocated_buffer);

  // Storage must still accept and retrieve new notifications after a rewrite
  Uuid i4;
  uuid_generate(&i4);
  TimelineItem e4 = e1;
  e4.header.id = i4;
  notification_storage_store(&e4);
  pbl_test_assert(notification_storage_get(&i4, &r));
  compare_notifications(&e4, &r);
  free(r.allocated_buffer);
}
