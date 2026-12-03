/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/util/pstring.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/time.h>

#include <pebble/services/notifications/ancs/ancs_notifications_util.h>
#include <pebble/services/time.h>
#include <resource/timeline_resource_ids.auto.h>

const ANCSAppMetadata *ancs_notifications_util_get_app_metadata(
    const struct pbl_bt_ancs_attr *app_id) {
  static const ANCSAppMetadata s_generic_app = {
#if PBL_COLOR
    .app_color = GColorClearARGB8,
#endif
    .icon_id = TIMELINE_RESOURCE_NOTIFICATION_GENERIC,
  };

  static const struct ANCSAppMetadata map[] = {
#include <pebble/services/notifications/ancs/ancs_known_apps.h>
  };

  for (unsigned int index = 0; index < PBL_ARRAY_SIZE(map); ++index) {
    const struct ANCSAppMetadata *mapping = &map[index];
    if (ancs_attr_equal_cstring(app_id, mapping->app_id)) {
      return mapping;
    }
  }

  // App ID doesn't match any of the known IDs:
  return &s_generic_app;
}

time_t ancs_notifications_util_parse_timestamp(const struct pbl_bt_ancs_attr *timestamp_attr) {
  PBL_ASSERTN(timestamp_attr);
  struct PBL_PACKED {
    char year[4];
    char month[2];
    char day[2];
    char T[1];
    char hour[2];
    char minute[2];
    char second[2];
    char Z[1];
  } timestamp;

  // Make sure the attribute is the length we expect and that it doesn't have random NULL
  // characters in the middle
  if (timestamp_attr->len < sizeof(timestamp) - 1 ||
      strnlen((char *)timestamp_attr->value, sizeof(timestamp) - 1) < sizeof(timestamp) - 1) {
    // invalid length
    return 0;
  }

  memcpy(&timestamp, timestamp_attr->value, sizeof(timestamp) - 1);
  timestamp.Z[0] = '\0';

  if (timestamp.year[0] != '2' || timestamp.year[1] != '0') {
    // invalid data, we have bigger fishes to fry than the year 2100 -FBO
    return 0;
  }

  struct pbl_tm time_tm = {};
  time_tm.tm_sec = atoi(timestamp.second);
  timestamp.second[0] = '\0';
  time_tm.tm_min = atoi(timestamp.minute);
  timestamp.minute[0] = '\0';
  time_tm.tm_hour = atoi(timestamp.hour);
  timestamp.T[0] = '\0';
  time_tm.tm_mday = atoi(timestamp.day);
  timestamp.day[0] = '\0';
  time_tm.tm_mon = atoi(timestamp.month) - 1;
  timestamp.month[0] = '\0';
  time_tm.tm_year = atoi(timestamp.year) - PBL_TM_YEAR_ORIGIN;

  // We have to assume that the timezone of the phone matches the timezone of the watch
  time_t sys_time = pbl_realtime();
  time_tm.tm_isdst = pbl_tz_is_dst(sys_time);
  time_tm.tm_gmtoff = pbl_tz_gmtoff() + (time_tm.tm_isdst ? pbl_tz_dst_offset() : 0);
  pbl_tz_abbr(time_tm.tm_zone, sys_time);

  return pbl_mktime(&time_tm);
}

bool ancs_notifications_util_is_phone(const struct pbl_bt_ancs_attr *app_id) {
  return (app_id && ancs_attr_equal_cstring(app_id, IOS_PHONE_APP_ID));
}

bool ancs_notifications_util_is_sms(const struct pbl_bt_ancs_attr *app_id) {
  return (app_id && ancs_attr_equal_cstring(app_id, IOS_SMS_APP_ID));
}

bool ancs_notifications_util_is_group_sms(const struct pbl_bt_ancs_attr *app_id,
                                          const struct pbl_bt_ancs_attr *subtitle) {
  if (!ancs_notifications_util_is_sms(app_id)) {
    return false;
  }

  // The defining feature of a group sms (vs a regular sms) is that it has a subtitle field
  if (!subtitle || subtitle->len == 0) {
    return false;
  }

  return true;
}
