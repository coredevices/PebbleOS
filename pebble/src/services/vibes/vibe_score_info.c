/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>
#include <pbl/kernel/fatal.h>
#include <pbl/util/size.h>

#include <pebble/services/vibes/vibe_score_info.h>
#include <resource/resource_ids.auto.h>

typedef enum AlertType {
  AlertType_Notifications = 1 << 0,
  AlertType_Calls = 1 << 1,
  AlertType_Alarms = 1 << 2,
  AlertType_AlarmsLPM = 1 << 3,
  AlertType_Hourly = 1 << 4,
  AlertType_OnDisconnect = 1 << 5,
  AlertType_All = AlertType_Notifications | AlertType_Calls | AlertType_Alarms | AlertType_Hourly |
      AlertType_OnDisconnect,
} AlertType;

typedef struct {
  const VibeScoreId id;
  const char *name;
  const int alert_types;
  const uint32_t resource_id;
} VibeScoreInfo;

#define VIBE_DEF(identifier, enum_name, name_str, alert_types_arg, res_id) \
  {.id = identifier, .name = name_str, .alert_types = alert_types_arg, .resource_id = res_id},

static const VibeScoreInfo S_VIBE_MAP[] = {
#include <pebble/services/vibes/vibes.def>
};
#undef VIBE_DEF

#define VIBE_MAP_SIZE PBL_ARRAY_SIZE(S_VIBE_MAP)

static const VibeScoreInfo *prv_vibe_score_find_info(VibeScoreId id) {
  for (unsigned int x = 0; x < VIBE_MAP_SIZE; x++) {
    if (S_VIBE_MAP[x].id == id) {
      return &S_VIBE_MAP[x];
    }
  }
  return nullptr;
}

uint32_t vibe_score_info_get_resource_id(VibeScoreId id) {
  const VibeScoreInfo *info = prv_vibe_score_find_info(id);
  return info ? info->resource_id : RESOURCE_ID_INVALID;
}

const char *vibe_score_info_get_name(VibeScoreId id) {
  const VibeScoreInfo *info = prv_vibe_score_find_info(id);
  return info ? info->name : "";
}

static int prv_get_index(VibeScoreId id) {
  for (unsigned int x = 0; x < VIBE_MAP_SIZE; x++) {
    if (S_VIBE_MAP[x].id == id) {
      return x;
    }
  }
  return 0;
}

static AlertType prv_alert_type_for_client(VibeClient client) {
  switch (client) {
    case VibeClient_Notifications:
      return AlertType_Notifications;
    case VibeClient_PhoneCalls:
      return AlertType_Calls;
    case VibeClient_Alarms:
      return AlertType_Alarms;
    case VibeClient_Hourly:
      return AlertType_Hourly;
    case VibeClient_OnDisconnect:
      return AlertType_OnDisconnect;
    default:
      pbl_panic();
  }
}

VibeScoreId vibe_score_info_cycle_next(VibeClient client, VibeScoreId curr_id) {
  const AlertType alert_type = prv_alert_type_for_client(client);

  unsigned int currently_showing_index = prv_get_index(curr_id);
  unsigned int search_index = (currently_showing_index + 1) % VIBE_MAP_SIZE;

  while (search_index != currently_showing_index) {
    if ((S_VIBE_MAP[search_index].alert_types & alert_type) == alert_type) {
      return S_VIBE_MAP[search_index].id;
    }
    search_index = (search_index + 1) % VIBE_MAP_SIZE;
  }

  return curr_id;
}

unsigned int vibe_score_info_get_ids_for_client(VibeClient client, VibeScoreId *ids,
                                                unsigned int max_ids) {
  const AlertType alert_type = prv_alert_type_for_client(client);
  unsigned int count = 0;
  for (unsigned int x = 0; x < VIBE_MAP_SIZE; x++) {
    if ((S_VIBE_MAP[x].alert_types & alert_type) == alert_type) {
      if (ids && count < max_ids) {
        ids[count] = S_VIBE_MAP[x].id;
      }
      count++;
    }
  }
  return count;
}

bool vibe_score_info_is_valid(VibeScoreId id) {
  const VibeScoreInfo *info = prv_vibe_score_find_info(id);
  return (id != VibeScoreId_Invalid) && info &&
         ((id == VibeScoreId_Disabled) || (info->resource_id != RESOURCE_ID_INVALID));
}
