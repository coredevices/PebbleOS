/* SPDX-FileCopyrightText: 2026 Angel Lopez */
/* SPDX-License-Identifier: Apache-2.0 */

#include <apps/normal/system/launcher/default/app_glance_notifications.h>
#include <apps/normal/system/launcher/default/app_glance_structured.h>
#include <fake_pbl_malloc.h>
#include <pbl_test.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/item.h>

static LauncherAppGlanceStructured s_structured_glance;
static int s_num_glance_changes;

KinoReel *kino_reel_create_with_resource_system(ResAppNum app_num, uint32_t resource_id) {
  static int s_icon;
  return (KinoReel *)&s_icon;
}

LauncherAppGlanceStructured *launcher_app_glance_structured_create(
    const Uuid *uuid, const LauncherAppGlanceStructuredImpl *impl, bool should_consider_slices,
    void *data) {
  s_structured_glance = (LauncherAppGlanceStructured){.impl = impl, .data = data};
  return &s_structured_glance;
}

void *launcher_app_glance_structured_get_data(LauncherAppGlanceStructured *structured_glance) {
  return structured_glance->data;
}

GTextNode *launcher_app_glance_structured_create_subtitle_text_node(
    LauncherAppGlanceStructured *structured_glance, GTextNodeTextDynamicUpdate update) {
  return nullptr;
}

void launcher_app_glance_structured_notify_service_glance_changed(
    LauncherAppGlanceStructured *structured_glance) {
  s_num_glance_changes++;
}

void notification_storage_iterate(bool (*iter_callback)(void *data,
                                                        SerializedTimelineItemHeader *header_id),
                                  void *data) {
  SerializedTimelineItemHeader header = {
    .common.id = UuidMake(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16),
  };
  iter_callback(data, &header);
}

// Like the real one, hands a buffer over to the caller
bool notification_storage_get(const Uuid *id, TimelineItem *item_out) {
  AttributeList attributes = {};
  attribute_list_add_cstring(&attributes, AttributeIdTitle, "Title");
  TimelineItem *item = timeline_item_create_with_attributes(
      0, 0, TimelineItemTypeNotification, LayoutIdNotification, &attributes, nullptr);
  attribute_list_destroy_list(&attributes);

  *item_out = *item;
  item->allocated_buffer = nullptr;
  timeline_item_destroy(item);
  return true;
}

PBL_TEST(app_glance_notifications, does_not_leak_notifications) {
  AppMenuNode node = {.name = "Notifications"};
  launcher_app_glance_notifications_create(&node);

  pbl_wire_publish(&notification_chan, (void *)(uintptr_t)NotificationAdded);
  pbl_test_assert_eq(s_num_glance_changes, 1);

  s_structured_glance.impl->destructor(&s_structured_glance);
  fake_pbl_malloc_check_net_allocs();
}
