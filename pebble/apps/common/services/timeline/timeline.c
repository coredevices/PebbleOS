/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/bluetooth/ancs.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/list.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>
#include <pbl/util/uuid.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/apps/system/timeline/pin_window.h>
#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/activity/activity_insights.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#include <pebble/services/chat.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/notifications/ancs/ancs.h>
#include <pebble/services/notifications/ancs/ancs_notifications_util.h>
#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/actions_endpoint.h>
#include <pebble/services/timeline/timeline.h>
#include <pebble/ui/modals/modal_manager.h>

PBL_LOG_MODULE_DEFINE(service_timeline, CONFIG_SERVICE_TIMELINE_LOG_LEVEL);

struct TimelineNode {
  ListNode node;
  int index;
  Uuid id;
  time_t timestamp;
  uint16_t duration;
  bool all_day;
};

static uint32_t i18n_key;

#define TIMELINE_FUTURE_WINDOW (3 * PBL_SEC_PER_DAY)
#define TIMELINE_PAST_WINDOW   (2 * PBL_SEC_PER_DAY)

static bool s_bulk_action_mode = false;
static bool s_async_remote_action_mode = false;

/////////////////////////
// Timeline Iterator
/////////////////////////

// Order of events in timeline:
// * All day events appear first
// * (All day events should be timestamped at midnight, the first second in the day)
// * Order all other events by time
// * For concurrent events: order by duration (shortest to longest), then by (TODO) A-Z
// * Events that occur now appear both in timeline past and timeline future until event ends
static int prv_time_comparator(void *a, void *b) {
  TimelineNode *node_a = (TimelineNode *)a;
  TimelineNode *node_b = (TimelineNode *)b;
  if (node_b->timestamp == node_a->timestamp) {
    if (node_b->all_day) {
      return -1;
    } else if (node_a->all_day) {
      return 1;
    } else {
      return (node_b->duration - node_a->duration);
    }
  } else {
    // Compare rather than subtract: the difference of two times may not fit an int
    return (node_b->timestamp > node_a->timestamp) - (node_b->timestamp < node_a->timestamp);
  }
}

static bool prv_filter(ListNode *found_node, void *data) {
  TimelineNode *node = (TimelineNode *)found_node;
  Uuid *uuid = (Uuid *)data;
  return uuid_equal(&node->id, uuid);
}

static TimelineNode *prv_find_by_uuid(TimelineNode *head, Uuid *uuid) {
  TimelineNode *node = (TimelineNode *)list_find((ListNode *)head, prv_filter, uuid);
  return node;
}

static bool prv_is_in_window(time_t node_timestamp, uint16_t node_duration, time_t timestamp) {
  time_t future_window = time_util_get_midnight_of(timestamp + TIMELINE_FUTURE_WINDOW);
  time_t past_window = time_util_get_midnight_of(timestamp - TIMELINE_PAST_WINDOW);
  time_t end_time = node_timestamp + (node_duration * PBL_SEC_PER_MIN);
  time_t start_time = node_timestamp;

  return !(start_time >= future_window || end_time < past_window);
}

static bool prv_show_event(TimelineNode *node, time_t timestamp, time_t midnight,
                           TimelineIterDirection direction, bool show_all_day_events) {
  // hide events outside of the window
  if (!prv_is_in_window(node->timestamp, node->duration, timestamp)) {
    return false;
  }

  // An event is in future until it ends
  const time_t fudge_time = node->duration * PBL_SEC_PER_MIN;
  // deal with all day events
  if (node->all_day && node->timestamp == midnight) {
    return show_all_day_events;
  } else if (direction == TimelineIterDirectionFuture) {
    return (node->timestamp >= timestamp - fudge_time);
  } else { // direction == TimelineIterDirectionPast
    return (node->timestamp < timestamp - fudge_time);
  }
}

// All day events show up in future if no timed events have passed today,
// i.e. no events exist between midnight today and now
// iterate and figure out if we had a timed event pass today
static bool prv_should_show_all_day_events(TimelineNode *head, time_t now, time_t today_midnight,
                                           TimelineIterDirection direction) {
  TimelineNode *current = head;
  // show in future / hide in past all day events unless we find a timed event
  // between midnight and now
  bool show = direction == TimelineIterDirectionFuture;
  while (current) {
    if (current->timestamp > now) {
      break;
    }
    if (!current->all_day && (current->timestamp >= today_midnight)) {
      show = !show;
      break;
    }
    current = (TimelineNode *)current->node.next;
  }
  return show;
}

static TimelineNode *prv_find_first_past(TimelineNode *head, time_t timestamp,
                                         time_t today_midnight, bool show_all_day_events) {
  TimelineNode *current = (TimelineNode *)list_get_tail((ListNode *)head);
  while (current) {
    if (prv_show_event(current, timestamp, today_midnight, TimelineIterDirectionPast,
                       show_all_day_events)) {
      break;
    }
    current = (TimelineNode *)current->node.prev;
  }
  return current;
}

static TimelineNode *prv_find_first_future(TimelineNode *head, time_t timestamp,
                                           time_t today_midnight, bool show_all_day_events) {
  TimelineNode *current = head;
  while (current) {
    if (prv_show_event(current, timestamp, today_midnight, TimelineIterDirectionFuture,
                       show_all_day_events)) {
      break;
    }
    current = (TimelineNode *)current->node.next;
  }
  return current;
}

static TimelineNode *prv_find_first(TimelineNode *head, TimelineIterDirection direction,
                                    time_t timestamp, time_t today_midnight,
                                    bool show_all_day_events) {
  if (direction == TimelineIterDirectionPast) {
    return prv_find_first_past(head, timestamp, today_midnight, show_all_day_events);
  } else {
    return prv_find_first_future(head, timestamp, today_midnight, show_all_day_events);
  }
}

static void prv_remove_node(TimelineNode **head, TimelineNode *node) {
  list_remove((ListNode *)node, (ListNode **)head, nullptr);
  applib_free(node);
}

static int prv_num_nodes_for_serialized_item(CommonTimelineItemHeader *header) {
  int num_days;
  if (header->all_day) {
    num_days = header->duration ? PBL_DIV_ROUND_UP(header->duration, PBL_MIN_PER_DAY) : 1;
  } else {
    // The span is the time between 0:00 on the first day of the event
    // and 24:00 on the last day of the event
    const time_t start_span = time_util_get_midnight_of(header->timestamp - PBL_SEC_PER_DAY + 1);
    const time_t end_span =
        time_util_get_midnight_of(header->timestamp + header->duration * PBL_SEC_PER_MIN - 1);
    const time_t full_span = end_span - start_span;
    num_days = full_span / PBL_SEC_PER_DAY;
  }
  return PBL_MAX(num_days, 1);
}

static void prv_set_nodes(TimelineNode *nodes[], CommonTimelineItemHeader *header, int num_nodes) {
  // Multiday events:
  // first day: timestamp at beginning of event, duration for rest of the day
  // middle days: all day events
  // end days: event at end time
  //
  // single event:
  // timestamp, duration are same as the original item
  nodes[0]->timestamp = timeline_item_get_tz_timestamp(header);
  const time_t midnight_first = time_util_get_midnight_of(nodes[0]->timestamp);
  if (num_nodes == 1) {
    nodes[0]->duration = header->duration;
  } else {
    // first item has correct timestamp, duration should make it last for the rest of the day
    const time_t until_midnight = midnight_first + PBL_SEC_PER_DAY - header->timestamp;
    nodes[0]->duration = until_midnight / PBL_SEC_PER_MIN;

    // last item at end of event, duration 0
    time_t endtime = header->timestamp + header->duration * PBL_SEC_PER_MIN;
    nodes[num_nodes - 1]->timestamp = endtime;
    nodes[num_nodes - 1]->duration = 0;
    nodes[num_nodes - 1]->all_day = false;
  }
  nodes[0]->all_day =
      (nodes[0]->duration == PBL_MIN_PER_DAY && nodes[0]->timestamp == midnight_first);

  // middle days are all day events
  time_t midnight = time_util_get_midnight_of(header->timestamp);
  for (int i = 1; i < num_nodes - 1; i++) {
    midnight += PBL_SEC_PER_DAY;
    nodes[i]->timestamp = midnight;
    nodes[i]->duration = PBL_MIN_PER_DAY;
    nodes[i]->all_day = true;
  }
}

static void prv_set_nodes_all_day(TimelineNode *nodes[], CommonTimelineItemHeader *header,
                                  int num_nodes) {
  // Multiday events:
  // Each day is an all day event

  time_t midnight;
  // iOS doesn't correctly send the timestamp at UTC midnight, rather it sends it in local time
  if (header->timestamp % PBL_SEC_PER_DAY != 0) {
    // NOT at UTC midnight, so presumably an iOS bug
    midnight = time_util_get_midnight_of(header->timestamp);
  } else {
    midnight = timeline_item_get_tz_timestamp(header);
  }
  for (int i = 0; i < num_nodes; i++) {
    nodes[i]->timestamp = midnight;
    nodes[i]->duration = PBL_MIN_PER_DAY;
    nodes[i]->all_day = true;
    midnight += PBL_SEC_PER_DAY;
  }
}

//! @return false if out of memory, with none of the nodes of the item added.
static bool prv_add_nodes_for_serialized_item(TimelineNode **list_head,
                                              CommonTimelineItemHeader *header) {
  int num_nodes = prv_num_nodes_for_serialized_item(header);
  TimelineNode *nodes[num_nodes];

  // copy UUID to all the nodes
  for (int i = 0; i < num_nodes; i++) {
    // each node requires its own malloc because each node must be individually free-able
    nodes[i] = applib_malloc_try(sizeof(TimelineNode));
    if (!nodes[i]) {
      // Long pins take a node per day: enough of them and the heap is full
      while (i > 0) {
        applib_free(nodes[--i]);
      }
      return false;
    }
    *(nodes[i]) = (TimelineNode){};
    nodes[i]->id = header->id;
  }

  if (header->all_day) {
    prv_set_nodes_all_day(nodes, header, num_nodes);
  } else {
    prv_set_nodes(nodes, header, num_nodes);
  }

  for (int i = 0; i < num_nodes; i++) {
    *list_head = (TimelineNode *)list_sorted_add((ListNode *)*list_head, (ListNode *)nodes[i],
                                                 prv_time_comparator, true);
  }
  return true;
}

static bool prv_each(struct pbl_settings_file *file, struct pbl_settings_record *info,
                     void *context) {
  // check entry is valid
  if (info->key_len != UUID_SIZE || info->val_len == 0) {
    return true; // continue iteration
  }

  TimelineNode **list_head = context;

  CommonTimelineItemHeader header;
  // we don't care about the attributes here, so we don't allocate space for them
  pbl_settings_read_val(file, (uint8_t *)&header, sizeof(CommonTimelineItemHeader));
  // Flags & Status are stored inverted.
  header.flags = ~header.flags;
  header.status = ~header.status;

  if (!prv_add_nodes_for_serialized_item(list_head, &header)) {
    // Must not fault in here, with the pin storage locked. The list keeps what fit.
    PBL_LOG_ERR("Out of memory for the timeline, pins left out");
    return false;
  }

  return true; // continue iteration
}
static void prv_set_indices(TimelineNode *timeline) {
  TimelineNode *node = timeline;
  int index = 0;
  while (node) {
    node->index = index;
    index++;
    node = (TimelineNode *)list_get_next((ListNode *)node);
  }
}

static int prv_first_event_comparator(TimelineNode *new_node, TimelineNode *old_node,
                                      TimelineIterDirection direction) {
  const time_t now = pbl_realtime();
  const time_t midnight = time_util_get_midnight_of(now);
  const bool show_all_day = false;
  const bool show_new = prv_show_event(new_node, now, midnight, direction, show_all_day);
  const bool show_old = prv_show_event(old_node, now, midnight, direction, show_all_day);
  if (show_new != show_old) {
    return (show_old ? 1 : 0) - (show_new ? 1 : 0);
  } else {
    return prv_time_comparator(old_node, new_node);
  }
}

static void prv_set_node_from_header(CommonTimelineItemHeader *header, TimelineNode *node_out) {
  prv_set_nodes(&(TimelineNode *){node_out}, header, 1 /* num_nodes */);
}

int timeline_item_time_comparator(CommonTimelineItemHeader *new_common,
                                  CommonTimelineItemHeader *old_common,
                                  TimelineIterDirection direction) {
  TimelineNode new_node;
  TimelineNode old_node;
  prv_set_node_from_header(new_common, &new_node);
  prv_set_node_from_header(old_common, &old_node);
  return prv_first_event_comparator(&new_node, &old_node, direction);
}

bool timeline_item_should_show(CommonTimelineItemHeader *header, TimelineIterDirection direction) {
  TimelineNode node;
  prv_set_node_from_header(header, &node);
  const time_t now = pbl_realtime();
  const time_t midnight = time_util_get_midnight_of(now);
  return prv_show_event(&node, now, midnight, direction, false /* show_all_day */);
}

#ifdef TIMELINE_SERVICE_DEBUG
static void prv_debug_print_pins(TimelineNode *node0) {
  TimelineNode *node = (TimelineNode *)list_get_head((ListNode *)node0);
  PBL_LOG_DBG("= = = = = = = =");
  while (node) {
    PBL_LOG_DBG("======");
    PBL_LOG_DBG("Node with id %x%x...", node->id.byte0, node->id.byte1);
    PBL_LOG_DBG("Index %d", node->index);
    PBL_LOG_DBG("Timestamp %ld", node->timestamp);
    PBL_LOG_DBG("Duration %hu", node->duration);
    PBL_LOG_DBG("All day? %s", node->all_day ? "True" : "False");
    PBL_LOG_DBG("Address %p", node);
    node = (TimelineNode *)node->node.next;
  }
}
#endif

// dummy iterator that always returns false
// Useful for when there aren't any items in pindb
// but we don't want an invalid iterator.
static bool prv_iter_dummy(IteratorState state) {
  return false;
}

static bool prv_iter_next(IteratorState state) {
  TimelineIterState *timeline_iter_state = (TimelineIterState *)state;
  if (timeline_iter_state->node == nullptr) {
    return false;
  }
  // keep a copy of the original node in case we go to the end without finding a new valid node
  TimelineNode *orig = timeline_iter_state->node;
  do {
    timeline_iter_state->node = (TimelineNode *)timeline_iter_state->node->node.next;
    if (timeline_iter_state->node == nullptr) {
      timeline_iter_state->node = orig;
      return false;
    }
  } while (!prv_show_event(timeline_iter_state->node, timeline_iter_state->start_time,
                           timeline_iter_state->midnight, timeline_iter_state->direction,
                           timeline_iter_state->show_all_day_events) ||
           !timeline_exists(&timeline_iter_state->node->id));

  timeline_item_free_allocated_buffer(&timeline_iter_state->pin);
  timeline_iter_state->pin = (TimelineItem){};

  int rv = pin_db_get(&timeline_iter_state->node->id, &timeline_iter_state->pin);
  timeline_iter_state->current_day =
      time_util_get_midnight_of(timeline_iter_state->node->timestamp);
  timeline_iter_state->index = timeline_iter_state->node->index;
#ifdef TIMELINE_SERVICE_DEBUG
  prv_debug_print_pins(timeline_iter_state->node);
#endif
  return (rv == 0);
}

static bool prv_iter_prev(IteratorState state) {
  TimelineIterState *timeline_iter_state = (TimelineIterState *)state;
  // at the past-most item
  if (timeline_iter_state->node == nullptr) {
    return false;
  }
  TimelineNode *orig = timeline_iter_state->node;
  do {
    timeline_iter_state->node = (TimelineNode *)timeline_iter_state->node->node.prev;
    if (timeline_iter_state->node == nullptr) {
      timeline_iter_state->node = orig;
      return false;
    }
  } while (!prv_show_event(timeline_iter_state->node, timeline_iter_state->start_time,
                           timeline_iter_state->midnight, timeline_iter_state->direction,
                           timeline_iter_state->show_all_day_events) ||
           !timeline_exists(&timeline_iter_state->node->id));

  timeline_item_free_allocated_buffer(&timeline_iter_state->pin);
  timeline_iter_state->pin = (TimelineItem){};

  int rv = pin_db_get(&timeline_iter_state->node->id, &timeline_iter_state->pin);
  timeline_iter_state->current_day =
      time_util_get_midnight_of(timeline_iter_state->node->timestamp);
  timeline_iter_state->index = timeline_iter_state->node->index;
#ifdef TIMELINE_SERVICE_DEBUG
  prv_debug_print_pins(timeline_iter_state->node);
#endif
  return (rv == 0);
}

static void prv_prune_ordered_timeline_list(TimelineNode **head) {
  TimelineNode *node = *head;
  TimelineNode *next_node;
  while (node) {
    next_node = (TimelineNode *)list_get_next((ListNode *)node);
    time_t end_time = node->timestamp + (node->duration * PBL_SEC_PER_MIN);
    if (pin_db_has_entry_expired(end_time)) {
      // remove the pin without emitting an event
      pin_db_delete((uint8_t *)&node->id, sizeof(Uuid));

      // remove the node from out list
      timeline_iter_remove_node(head, node);
    } else {
      break; // the list is ordered so we are done
    }
    node = next_node;
  }
}

static void prv_put_outgoing_call_event(uint32_t call_identifier, const char *caller_id) {
  const PebblePhoneEvent event = {
    .type = PhoneEventType_Outgoing,
    .source = PhoneCallSource_ANCS_Legacy,
    .call_identifier = call_identifier,
    .caller = phone_call_util_create_caller(caller_id, nullptr),
  };

  phone_call_service_put_event(&event);
}

///////////////////////////////////////////////////
// Public functions
//////////////////////////////////////////////////

int timeline_init(TimelineNode **timeline) {
  PBL_LOG_DBG("Starting to build list.");
  int rv = pin_db_each(prv_each, timeline);
  prv_prune_ordered_timeline_list(timeline);
  prv_set_indices(*timeline);
  PBL_LOG_DBG("Finished building list.");
#ifdef TIMELINE_SERVICE_DEBUG
  prv_debug_print_pins(*timeline);
#endif
  return rv;
}

bool timeline_add(TimelineItem *item) {
  return (0 == pin_db_insert_item(item));
}

bool timeline_exists(Uuid *id) {
  return (pin_db_get_len((uint8_t *)id, UUID_SIZE) > 0);
}

bool timeline_remove(const Uuid *id) {
  // Use BlobDB directly in order to emit the BlobDB delete event
  return (0 == blob_db_delete(BlobDBIdPins, (uint8_t *)id, UUID_SIZE));
}

TimelineIterDirection timeline_direction_for_item(TimelineItem *item, TimelineNode *timeline,
                                                  time_t now) {
  if (item->header.all_day) {
    time_t today_midnight = time_util_get_midnight_of(now);
    if (today_midnight > item->header.timestamp ||
        prv_should_show_all_day_events(timeline, now, today_midnight, TimelineIterDirectionPast)) {
      return TimelineIterDirectionPast;
    } else {
      return TimelineIterDirectionFuture;
    }
  } else if (item->header.timestamp < now) {
    return TimelineIterDirectionPast;
  } else {
    return TimelineIterDirectionFuture;
  }
}

bool timeline_nodes_equal(TimelineNode *a, TimelineNode *b) {
  if (a == nullptr || b == nullptr) {
    return (a == b);
  }
  return (uuid_equal(&a->id, &b->id) && (a->timestamp == b->timestamp));
}

bool timeline_get_originator_id(const TimelineItem *item, Uuid *uuid) {
  TimelineItem pin = {};
  const TimelineItem *pin_p;

  switch (item->header.type) {
    case TimelineItemTypeReminder:
      // Follow the parent id to get to the owner pin
      if (pin_db_get(&item->header.parent_id, &pin) != 0) {
        *uuid = UUID_INVALID;
        return false;
      }
      pin_p = &pin;
      break;
    case TimelineItemTypePin:
    case TimelineItemTypeNotification:
      // Some notifications have parent pins, some don't. If this one has a parent pin, follow it
      if (pin_db_get(&item->header.parent_id, &pin) == 0) {
        pin_p = &pin;
      } else {
        pin_p = item;
      }
      break;
    default:
      // Invalid item type
      *uuid = UUID_INVALID;
      return false;
  }

  *uuid = pin_p->header.parent_id;
  if (pin_p == &pin) {
    timeline_item_free_allocated_buffer(&pin);
  }
  return true;
}

//
// Iter functions
//

// return true if removed a node, false if non left
void timeline_iter_remove_node(TimelineNode **head, TimelineNode *node) {
  PBL_ASSERTN(node);
  prv_remove_node(head, node);
}

// return true if removed a node, false if non left
bool timeline_iter_remove_node_with_id(TimelineNode **head, Uuid *key) {
  // potentially more than one item with this UUID key since multiday events
  TimelineNode *node = prv_find_by_uuid(*head, key);
  if (node) {
    timeline_iter_remove_node(head, node);
    return true;
  } else {
    return false;
  }
}

int timeline_iter_init(Iterator *iter, TimelineIterState *iter_state, TimelineNode **head,
                       TimelineIterDirection direction, time_t timestamp) {
  iter_state->direction = direction;
  iter_state->start_time = timestamp;
  iter_state->midnight = time_util_get_midnight_of(timestamp);
  iter_state->current_day = iter_state->midnight;
  iter_state->show_all_day_events =
      prv_should_show_all_day_events(*head, timestamp, iter_state->midnight, direction);
  TimelineNode *node = prv_find_first(*head, direction, timestamp, iter_state->midnight,
                                      iter_state->show_all_day_events);
  if (node == nullptr) {
    iter_init(iter, prv_iter_dummy, prv_iter_dummy, iter_state);
    return -ENOENT;
  }

  int rv = pin_db_get(&node->id, &iter_state->pin);
  if (rv != 0) {
    iter_state->pin = (TimelineItem){};
    iter_init(iter, prv_iter_dummy, prv_iter_dummy, iter_state);
    return rv;
  }

  iter_state->node = node;
  iter_state->current_day = time_util_get_midnight_of(node->timestamp);
  iter_state->index = iter_state->node->index;
  if (direction == TimelineIterDirectionPast) {
    iter_init(iter, prv_iter_prev, prv_iter_next, iter_state);
  } else { // Future
    iter_init(iter, prv_iter_next, prv_iter_prev, iter_state);
  }

  return rv;
}

void timeline_iter_copy_state(TimelineIterState *dst_state, TimelineIterState *src_state,
                              Iterator *dst_iter, Iterator *src_iter) {
  PBL_ASSERTN(dst_state && src_state && dst_iter && src_iter);

  timeline_item_free_allocated_buffer(&dst_state->pin);

  *dst_state = *src_state;
  dst_state->pin = (TimelineItem){};

  *dst_iter = *src_iter;
  dst_iter->state = dst_state;
}

void timeline_iter_deinit(Iterator *iter, TimelineIterState *iter_state, TimelineNode **head) {
  TimelineNode *node = *head;
  while (node) {
    TimelineNode *old = node;
    node = (TimelineNode *)node->node.next;
    prv_remove_node(head, old);
  }
  *head = nullptr;

  // free the currently allocated item in the iterator
  timeline_item_free_allocated_buffer(&iter_state->pin);
  iter_init(iter, prv_iter_dummy, prv_iter_dummy, iter_state);
}

void timeline_iter_refresh_pin(TimelineIterState *iter_state) {
  // no-op if the item doesn't exist
  if (timeline_exists(&iter_state->pin.header.id)) {
    timeline_item_free_allocated_buffer(&iter_state->pin);
    Uuid id = iter_state->pin.header.id;
    iter_state->pin = (TimelineItem){};
    pin_db_get(&id, &iter_state->pin);
  }
}

bool timeline_add_missed_call_pin(TimelineItem *pin, uint32_t uid) {
  uuid_generate(&pin->header.id);
  pin->header.layout = LayoutIdGeneric;
  pin->header.type = TimelineItemTypePin;
  pin->header.from_watch = true;
  pin->header.ancs_uid = uid;

  // patch the dismiss action to be a remove action
  TimelineItemAction *remove_action = timeline_item_find_dismiss_action(pin);
  if (remove_action) {
    // This i18n'd string is leaked, but only ever allocated once
    remove_action->attr_list.attributes[1].cstring = (char *)pbl_i18n_get("Remove", &i18n_key);
    remove_action->type = TimelineItemActionTypeRemove;
  }

  return timeline_add(pin);
}

//
// Actions functions
//

static void prv_put_notification_action_result(const Uuid *id, const char *msg,
                                               uint32_t timeline_res_id, ActionResultType type) {
  // send action result event
  PebbleSysNotificationActionResult *action_result =
      pbl_malloc_check(sizeof(PebbleSysNotificationActionResult) + 2 * sizeof(Attribute));

  AttributeList result_attributes = {
    .num_attributes = 2,
    .attributes = (Attribute *)(((uint8_t *)action_result) + sizeof(*action_result)),
  };
  result_attributes.attributes[0].id = AttributeIdSubtitle;
  result_attributes.attributes[0].cstring = (char *)msg;
  result_attributes.attributes[1].id = AttributeIdIconLarge;
  result_attributes.attributes[1].uint32 = timeline_res_id;

  *action_result = (PebbleSysNotificationActionResult){
    .id = *id,
    .type = type,
    .attr_list = result_attributes,
  };
  notifications_handle_notification_action_result(action_result);
}

static void prv_do_remote_action(const Uuid *id, TimelineItemActionType type, uint8_t action_id,
                                 const AttributeList *attributes, bool do_async) {
  if (pbl_pp_session_get_system()) {
    timeline_action_endpoint_invoke_action(id, type, action_id, attributes, do_async);
  } else {
    // We know we aren't connected, don't wait around for a response that won't come
    prv_put_notification_action_result(
        id, pbl_i18n_get("Can't connect. Relaunch Pebble Time app on phone.", &i18n_key),
        TIMELINE_RESOURCE_GENERIC_WARNING, ActionResultTypeFailure);
  }
}

static void prv_remove_pin_action(const TimelineItem *item, const TimelineItemAction *action,
                                  const AttributeList *attributes) {
  if (item->header.from_watch) {
    // remove it via BlobDB
    blob_db_delete(BlobDBIdPins, (uint8_t *)&item->header.id, UUID_SIZE);

    // This i18n'd string is leaked, but only ever allocated once
    prv_put_notification_action_result(&item->header.id, pbl_i18n_get("Removed", &i18n_key),
                                       TIMELINE_RESOURCE_RESULT_DELETED, ActionResultTypeSuccess);
  } else {
    const bool do_async = true;
    prv_do_remote_action(&item->header.id, action->type, action->id, attributes, do_async);
  }
}

static void prv_dismiss_local_notification_action(const TimelineItem *item) {
  // This i18n'd string is leaked, but only ever allocated once
  prv_put_notification_action_result(&item->header.id, pbl_i18n_get("Dismissed", &i18n_key),
                                     TIMELINE_RESOURCE_RESULT_DISMISSED, ActionResultTypeSuccess);
}

static void prv_perform_ancs_negative_action(const TimelineItem *item,
                                             const TimelineItemAction *action) {
  uint8_t action_id =
      attribute_get_uint8(&action->attr_list, AttributeIdAncsAction, TIMELINE_INVALID_ACTION_ID);

  // Try to load the ancs id from attributes first in case the item's parent id points to another
  // timeline item. If the attribute isn't found, we assume the ancs id is stored in the header
  uint32_t ancs_uid =
      attribute_get_uint32(&action->attr_list, AttributeIdAncsId, item->header.ancs_uid);

  PBL_LOG_DBG("Perform ancs notification action (%" PRIu32 ", %" PRIu8 ")", ancs_uid, action_id);
  ancs_perform_action(ancs_uid, action_id);

  if (!timeline_is_bulk_ancs_action_mode_enabled()) {
    // This i18n'd string is leaked, but only ever allocated once
    char *msg_i18n = pbl_i18n_noop("Dismissed");
    int res_id = TIMELINE_RESOURCE_RESULT_DISMISSED;

    if (action->type == TimelineItemActionTypeAncsDelete) {
      msg_i18n = pbl_i18n_noop("Deleted");
      res_id = TIMELINE_RESOURCE_RESULT_DELETED;
    }
    prv_put_notification_action_result(&item->header.id, pbl_i18n_get(msg_i18n, &i18n_key), res_id,
                                       ActionResultTypeSuccess);
  } else {
    // Bulk mode suppresses the per-item dialog, but we must still remove the notification from the
    // UI ourselves; the phone only echoes a removal for notifications still in its center.
    notifications_handle_notification_removed((Uuid *)&item->header.id);
  }
}

static void prv_get_pin_and_push_pin_window(void *data) {
  Uuid *parent_id = data;
  TimelineItem *pin = applib_malloc(sizeof(TimelineItem)); // cleaned-up by the modal
  if (pin && pin_db_get(parent_id, pin) == 0) {
    timeline_pin_window_push_modal(pin);
  } else {
    PBL_LOG_ERR("Failed to fetch parent pin");
  }
  pbl_free(parent_id);
}

static void prv_perform_health_response_action(const TimelineItem *item,
                                               const TimelineItemAction *action) {
  // This i18n'd string is leaked, but only ever allocated once
  const char *message = attribute_get_string(&action->attr_list, AttributeIdBody,
                                             (char *)pbl_i18n_get("Thanks!", &i18n_key));

  const uint32_t timeline_res_id =
      attribute_get_uint32(&action->attr_list, AttributeIdIconLarge, TIMELINE_RESOURCE_THUMBS_UP);

  prv_put_notification_action_result(&item->header.id, message, timeline_res_id,
                                     ActionResultTypeSuccess);
}

void timeline_enable_ancs_bulk_action_mode(bool enable) {
  s_bulk_action_mode = enable;
}

bool timeline_is_bulk_ancs_action_mode_enabled(void) {
  return s_bulk_action_mode;
}

void timeline_enable_async_remote_action_mode(bool enable) {
  s_async_remote_action_mode = enable;
}

typedef struct OpenAppContext {
  struct pbl_wire_subscriber subscriber;
  AppInstallId install_id;
} OpenAppContext;

static void prv_app_render_ready(void *data, void *context) {
  OpenAppContext *ctx = context;

  if (ctx->install_id == app_manager_get_current_app_id()) {
    WindowStack *window_stack = modal_manager_get_window_stack(ModalPriorityNotification);
    window_stack_pop_all(window_stack, true /* animated */);
  }

  pbl_wire_unsubscribe(&ctx->subscriber);
  pbl_free(ctx);
}

#ifdef CONFIG_SERVICE_SEND_TEXT_SERVICE
static void prv_close_chat_notification(void *context) {
  window_stack_pop_all(modal_manager_get_window_stack(ModalPriorityNotification), true);
}
#endif

void timeline_invoke_action(const TimelineItem *item, const TimelineItemAction *action,
                            const AttributeList *attributes) {
  char uuid_buffer[UUID_STRING_BUFFER_LENGTH];
  uuid_to_string(&item->header.parent_id, uuid_buffer);

  switch (action->type) {
#ifdef CONFIG_SERVICE_SEND_TEXT_SERVICE
    case TimelineItemActionTypeOpenChat: {
      const Attribute *id = attribute_find(&action->attr_list, AttributeIdChatId);
      const AttributeList *attrs = &item->attr_list;
      bool opened = false;
      if (id) {
        opened = chat_launch_notification((const Uuid *)id->uuid, nullptr);
      } else if (item->header.type == TimelineItemTypeNotification) {
        static const Uuid android_source = UUID_NOTIFICATIONS_DATA_SOURCE;
        const char *app = "";
        if (item->header.ancs_notif) {
          app = attribute_get_string(attrs, AttributeIdiOSAppIdentifier, "");
          if (strcmp(app, IOS_SMS_APP_ID))
            break;
        } else if (!uuid_equal(&item->header.parent_id, &android_source)) {
          break;
        }
        const ChatRequest find = {
          .command = ChatFind,
          .app_id = app,
          .time = item->header.timestamp * 1000LL,
          .title = attribute_find(attrs, AttributeIdTitle)
                       ? attribute_get_string(attrs, AttributeIdTitle, "")
                       : attribute_get_string(attrs, AttributeIdSender, ""),
          .subtitle = attribute_get_string(attrs, AttributeIdSubtitle, ""),
          .body = attribute_get_string(attrs, AttributeIdBody, ""),
        };
        opened = chat_launch_notification(nullptr, &find);
      }
      // Popping the modal here would free the menu inside its own action callback.
      if (opened)
        main_work_call(prv_close_chat_notification, nullptr);
      break;
    }
#endif
    case TimelineItemActionTypeOpenWatchApp: {
      // find parent app
      AppInstallId install_id = app_install_get_id_for_uuid(&item->header.parent_id);
      if (install_id == INSTALL_ID_INVALID) {
        // This should never happen... but we're not quite there yet
        PBL_LOG_ERR("Could not find parent app %s for pin", uuid_buffer);
        return;
      }
      // fetch the relevant attribute
      const uint32_t launch_code =
          attribute_get_uint32(&action->attr_list, AttributeIdLaunchCode, 0);
      app_manager_put_launch_app_event(&(AppLaunchEventConfig){
        .id = install_id,
        .common.args = (void *)(uintptr_t)launch_code,
        .common.reason = APP_LAUNCH_TIMELINE_ACTION,
      });
      PBL_LOG_INFO("Opening watch app %s", uuid_buffer);

      // Wait for the app we just launched to have something to render before hiding all modals.
      // If we don't we'll end up with flashing in a blank framebuffer.
      OpenAppContext *ctx = pbl_malloc_check(sizeof(OpenAppContext));
      *ctx = (OpenAppContext){
        .subscriber =
            {
              .chan = &app_render_ready_chan,
              .fn = prv_app_render_ready,
              .context = ctx,
            },
        .install_id = install_id,
      };
      pbl_wire_subscribe(&ctx->subscriber);
      break;
    }
    case TimelineItemActionTypeOpenPin: {
      Uuid *parent_id = pbl_malloc(sizeof(Uuid));
      if (parent_id) {
        *parent_id = item->header.parent_id;
        main_work_call(prv_get_pin_and_push_pin_window, parent_id);
        PBL_LOG_INFO("Opening parent pin %s", uuid_buffer);
      }
      break;
    }
    case TimelineItemActionTypeAncsDial: {
      const char *caller_id = attribute_get_string(&item->attr_list, AttributeIdTitle, "Unknown");
      prv_put_outgoing_call_event(item->header.ancs_uid, caller_id);
      notifications_handle_notification_action_result(nullptr);
      ancs_perform_action(item->header.ancs_uid, PBL_BT_ANCS_ACTION_POSITIVE);
      break;
    }
    // TODO: a positive action is not necessarily a dismiss
    case TimelineItemActionTypeAncsPositive:
    case TimelineItemActionTypeAncsNegative:
    case TimelineItemActionTypeAncsDelete: {
      prv_perform_ancs_negative_action(item, action);
      notification_storage_set_status(&item->header.id, TimelineItemStatusDismissed);
      break;
    }
    case TimelineItemActionTypeDismiss:
      // This is a notification that was sourced from timeline. The mobile phone does not care
      // about dismissing it. We just confirm and dismiss locally.
      if (item->header.from_watch ||
          (((item->header.type == TimelineItemTypeNotification) ||
            (item->header.type == TimelineItemTypeReminder)) &&
           !timeline_get_private_data_source((Uuid *)&item->header.parent_id))) {
        prv_dismiss_local_notification_action(item);
        return;
      }

      [[fallthrough]];
    case TimelineItemActionTypeGeneric:
    case TimelineItemActionTypeResponse:
    case TimelineItemActionTypeAncsResponse:
    case TimelineItemActionTypeAncsGeneric:
    case TimelineItemActionTypeHttp:
    case TimelineItemActionTypeComplete:
    case TimelineItemActionTypePostpone:
    case TimelineItemActionTypeRemoteRemove: {
      // remote action, send it to the phone
      const bool do_async = s_async_remote_action_mode;
      prv_do_remote_action(&item->header.id, action->type, action->id, attributes, do_async);
      break;
    }
    case TimelineItemActionTypeRemove:
      prv_remove_pin_action(item, action, attributes);
      break;
    case TimelineItemActionTypeInsightResponse:
      prv_perform_health_response_action(item, action);
      break;
    default:
      PBL_LOG_ERR("Action type not implemented: %d", action->type);
      break;
  }
}

///////////////////////////////////
//! Timeline datasource functions
///////////////////////////////////

typedef struct {
  Uuid id;
  const char *name;
} PrivateDataSourceInfo;

static const PrivateDataSourceInfo s_data_sources[] = {
  {
    .id = UUID_NOTIFICATIONS_DATA_SOURCE,
    .name = pbl_i18n_noop("Notifications"),
  },
  {
    .id = UUID_CALENDAR_DATA_SOURCE,
    .name = pbl_i18n_noop("Calendar"),
  },
  {
    .id = UUID_WEATHER_DATA_SOURCE,
    .name = pbl_i18n_noop("Weather"),
  },
  {
    .id = UUID_REMINDERS_DATA_SOURCE,
    .name = pbl_i18n_noop("Reminders"),
  },
  {
    .id = UUID_ALARMS_DATA_SOURCE,
    .name = pbl_i18n_noop("Alarms"),
  },
  {
    .id = UUID_HEALTH_DATA_SOURCE,
    .name = pbl_i18n_noop("Health"),
  },
  {
    .id = UUID_INTERCOM_DATA_SOURCE,
    .name = pbl_i18n_noop("Intercom"),
  },
};

const char *timeline_get_private_data_source(Uuid *parent_id) {
  for (int i = 0; i < (int)PBL_ARRAY_SIZE(s_data_sources); i++) {
    if (uuid_equal(parent_id, &s_data_sources[i].id)) {
      return s_data_sources[i].name;
    }
  }
  return nullptr;
}
