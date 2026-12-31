/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "rtc_sync.h"
#include "tz_storage.h"

#include <pbl/analytics/analytics.h>
#include <pbl/cron/cron.h>
#include <pbl/i18n/i18n.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/string.h>
#include <pbl/util/testing.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <pebble/applib/pbl_std/timelocal.h>
#include <pebble/core/event_loop.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/clock.h>
#include <pebble/services/light.h>
#include <pebble/services/notifications/do_not_disturb.h>
#include <pebble/services/services_normal.h>
#include <pebble/services/time.h>
#include <pebble/services/timezone_database.h>
#include <pebble/services/wakeup.h>
#include <pebble/shell/prefs.h>
#include <pebble/syscalls.h>
#include <pebble/system/panic.h>

#ifdef CONFIG_SERVICE_NOTIFICATIONS
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/services/notifications/do_not_disturb.h>
#include <pebble/services/vibes/vibe_client.h>
#include <pebble/services/vibes/vibe_score.h>
#endif

#include <errno.h>
#include <stdio.h>

// An SDK older than SDK_VERSION, or a toolchain from PATH, can bring a libc with a 32-bit time_t
static_assert(sizeof(time_t) == 8,
              "the firmware needs a 64-bit time_t: use the SDK version in SDK_VERSION");

PBL_LOG_MODULE_DEFINE(service_clock, CONFIG_SERVICE_CLOCK_LOG_LEVEL);

#define UNKNOWN_TIMEZONE_ID (-1)

static const uint16_t protocol_time_endpoint_id = 11;

static struct pbl_wallclock_work s_dst_checker;
static bool s_was_dst;

#ifdef CONFIG_SERVICE_NOTIFICATIONS
// Armed once the services the chime path uses are initialized.
static bool s_hourly_chime_armed;
#define HOURLY_CHIME_GRACE_PERIOD_SECONDS 5
#endif

static time_t prv_migrate_local_time_to_UTC(time_t local_time) {
  return pbl_tz_local_to_utc(local_time);
}

typedef struct PBL_PACKED {
  // Mirrors the Pebble Protocol time endpoint payload (big endian).
  uint32_t utc_time;                      // UTC timestamp, unsigned to reach past 2038
  int16_t utc_offset_min;                 // local timestamp - UTC timestamp in mins
  int8_t region_name_len;                 // timezone name length
  char region_name[TIMEZONE_NAME_LENGTH]; // timezone name string
} TimezoneCBData;

// Same as TimezoneCBData with a 64-bit time, from phones advertising the time64 capability.
typedef struct PBL_PACKED {
  int64_t utc_time;
  int16_t utc_offset_min;
  int8_t region_name_len;
  char region_name[TIMEZONE_NAME_LENGTH];
} TimezoneCBData64;

#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE
static time_t prv_clock_dstrule_to_timestamp(bool is_end, const TimezoneInfo *tz_info,
                                             const TimezoneDSTRule *rule, int year) {
  struct pbl_tm time_tm = {
    .tm_min = rule->minute,
    .tm_hour = rule->hour,
    .tm_mday = rule->mday,
    .tm_mon = rule->month,
    .tm_year = year,
    .tm_gmtoff = 0,
    .tm_isdst = 0,
  };
  // A few countries actually have their DST rule on the midnight AFTER a day
  // This is subtly different from the midnight OF a day.
  if (rule->hour >= PBL_HOUR_PER_DAY) {
    time_tm.tm_hour %= PBL_HOUR_PER_DAY;
  }
  // Brazil delays DST end by one week every 3 years for elections
  if (tz_info->dst_id == DSTID_BRAZIL && (((PBL_TM_YEAR_ORIGIN + year) % 3) == 2) && is_end) {
    time_tm.tm_mday += PBL_DAY_PER_WEEK;
  }
  time_t uxtime = pbl_mktime(&time_tm);
  pbl_gmtime_r(&uxtime, &time_tm);

  for (int i = 0; i < PBL_DAY_PER_WEEK; i++) { // max is DAYS_PER_WEEK to find a day_of_week
    // we also have to check month here, as leap-year case puts us 1 day past feb
#define DSTRULE_WDAY_ANY (255)
    if ((time_tm.tm_wday == rule->wday || rule->wday == DSTRULE_WDAY_ANY) &&
        time_tm.tm_mon == rule->month) {
      break;
    }
    time_tm.tm_mday += (rule->flag & TIMEZONE_FLAG_DAY_DECREMENT) ? -1 : 1;
    uxtime = pbl_mktime(&time_tm);
    pbl_gmtime_r(&uxtime, &time_tm);
  }

  if (rule->hour >= PBL_HOUR_PER_DAY) {
    time_tm.tm_mday += rule->hour / PBL_HOUR_PER_DAY;
    uxtime = pbl_mktime(&time_tm);
    pbl_gmtime_r(&uxtime, &time_tm);
  }

  if (rule->flag & TIMEZONE_FLAG_STANDARD_TIME) { // Standard time (not wall time)
    time_tm.tm_gmtoff = tz_info->tm_gmtoff;
    time_tm.tm_isdst = 0;
  } else if (rule->flag & TIMEZONE_FLAG_UTC_TIME) { // UTC
    time_tm.tm_gmtoff = 0;
    time_tm.tm_isdst = 0;
  } else { // Wall time
    time_tm.tm_gmtoff = tz_info->tm_gmtoff;
    time_tm.tm_isdst = is_end;
  }
  // Lord Howe Island has a half-hour DST
  if (tz_info->dst_id == DSTID_LORDHOWE) {
    uxtime -= time_tm.tm_isdst ? PBL_SEC_PER_HOUR / 2 : 0;
  } else {
    uxtime -= time_tm.tm_isdst ? PBL_SEC_PER_HOUR : 0;
  }
  uxtime -= time_tm.tm_gmtoff;
  return uxtime;
}
#endif // CONFIG_SERVICE_TIMEZONE_DATABASE

PBL_T_STATIC void prv_update_dstrule_timestamps_by_dstzone_id(TimezoneInfo *tz_info,
                                                              time_t utc_time) {
  if (tz_info->dst_id == 0) {
    tz_info->dst_start = 0;
    tz_info->dst_end = 0;
    return;
  }

#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE

  // Load the pair of TimezoneDSTRule objects from the timezone database

  TimezoneDSTRule dst_rule_begin;
  TimezoneDSTRule dst_rule_end;

  if (!timezone_database_load_dst_rule(tz_info->dst_id, &dst_rule_begin, &dst_rule_end)) {
    // No DST rule or invalid DST ID. Either way just clear the DST information.
    tz_info->dst_start = 0;
    tz_info->dst_end = 0;
    return;
  }

  struct pbl_tm current_tm;
  pbl_gmtime_r(&utc_time, &current_tm);

  // Calculate the timestamps of the start and ends of DST for the previous year, the current
  // year, and the next year.

#define DST_YEARS_RANGE  3
#define DST_YEARS_OFFSET 1
  time_t dst_start_stamps[DST_YEARS_RANGE];
  time_t dst_end_stamps[DST_YEARS_RANGE];
  for (int i = 0; i < DST_YEARS_RANGE; i++) {
    const int year = current_tm.tm_year + (i - DST_YEARS_OFFSET);

    dst_start_stamps[i] = prv_clock_dstrule_to_timestamp(false, tz_info, &dst_rule_begin, year);
    dst_end_stamps[i] = prv_clock_dstrule_to_timestamp(true, tz_info, &dst_rule_end, year);
  }

  //  Figure out which timestamps are relevant to us

  int start_idx = DST_YEARS_OFFSET;
  int end_idx = DST_YEARS_OFFSET;

  if (dst_start_stamps[start_idx] > dst_end_stamps[end_idx]) {
    start_idx--;
  }

  if (dst_start_stamps[start_idx] < utc_time && dst_end_stamps[end_idx] < utc_time) {
    start_idx++;
    end_idx++;
  }

  tz_info->dst_start = dst_start_stamps[start_idx];
  tz_info->dst_end = dst_end_stamps[end_idx];

#endif // CONFIG_SERVICE_TIMEZONE_DATABASE
}

// The DST period that ended before tz_info's, or zeros if there is none.
static void prv_get_prev_dst(const TimezoneInfo *tz_info, time_t *prev_start, time_t *prev_end) {
  *prev_start = 0;
  *prev_end = 0;
#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE
  TimezoneDSTRule dst_rule_begin;
  TimezoneDSTRule dst_rule_end;

  if ((tz_info->dst_id == 0) || (tz_info->dst_start == 0) ||
      !timezone_database_load_dst_rule(tz_info->dst_id, &dst_rule_begin, &dst_rule_end)) {
    return;
  }

  struct pbl_tm start_tm;
  pbl_gmtime_r(&tz_info->dst_start, &start_tm);

  // The previous period ends last before the current one starts, and starts last before that
  for (int year = start_tm.tm_year - 1; year <= start_tm.tm_year; year++) {
    const time_t end = prv_clock_dstrule_to_timestamp(true, tz_info, &dst_rule_end, year);
    if (end < tz_info->dst_start) {
      *prev_end = PBL_MAX(*prev_end, end);
    }
  }
  for (int year = start_tm.tm_year - 1; year <= start_tm.tm_year; year++) {
    const time_t start = prv_clock_dstrule_to_timestamp(false, tz_info, &dst_rule_begin, year);
    if (start < *prev_end) {
      *prev_start = PBL_MAX(*prev_start, start);
    }
  }
#endif
}

static void prv_set_timezone(const TimezoneInfo *tz_info) {
  time_t prev_start;
  time_t prev_end;
  prv_get_prev_dst(tz_info, &prev_start, &prev_end);
  time_util_update_timezone(tz_info, prev_start, prev_end);
}

// Should only called by prv_update_time_info_and_generate_event()!
static void prv_handle_timezone_set(TimezoneInfo *tz_info) {
  prv_set_timezone(tz_info);

  tz_storage_save(tz_info);
}

static void prv_clock_get_timezone_info_from_region_id(int16_t region_id, time_t utc_time,
                                                       TimezoneInfo *tz_info) {
#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE
  timezone_database_load_region_info(region_id, tz_info);
  prv_update_dstrule_timestamps_by_dstzone_id(tz_info, utc_time);
#else
  *tz_info = (TimezoneInfo){.dst_id = 0};
#endif
}

struct prv_time_change {
  int utc_time_delta;
  int gmt_offset_delta;
  bool dst_changed;
};

static void prv_time_changed(void *data) {
#ifdef CONFIG_SERVICE_SERVICES_NORMAL
  const struct prv_time_change *change = data;

  if (launcher_panic_get_current_error()) {
    services_normal_handle_time_change();
    return;
  }

  // The phone and watch time may be out of sync by a second or two (since
  // we don't account for the time it takes for the request to change the
  // time to propagate to the watch). Thus only update our alarm time if
  // the timezone has changed or a 'substantial' time has passed, or DST
  // state has changed.
  if (change->gmt_offset_delta != 0 || change->dst_changed ||
      PBL_ABS(change->utc_time_delta) > 15) {
    alarm_handle_clock_change();
    wakeup_handle_significant_clock_change();
    pbl_cron_handle_clock_change(change->utc_time_delta, change->gmt_offset_delta,
                                 change->dst_changed);
  } else {
    pbl_cron_handle_clock_correction();
  }

  // Always reschedule wakeup timers on any time change to prevent timers from
  // firing early/late. Wakeup timers use tick-based relative scheduling, so even
  // small time changes (or time resets from crashes) can cause significant skew.
  // This is critical for app wakeup events that must fire at precise times.
  wakeup_handle_clock_change();

  // TODO: evaluate if these need to change on every time update
  do_not_disturb_handle_clock_change();
#ifdef CONFIG_BACKLIGHT_HAS_COLOR
  light_handle_clock_change();
#endif

  services_normal_handle_time_change();
#endif
}

// Saturated, so that a jump of about a multiple of 2^32 s doesn't read as a small correction.
static int prv_saturate_delta(time_t delta) {
  return (int)PBL_CLAMP(delta, -(time_t)INT32_MAX, (time_t)INT32_MAX);
}

static void prv_put_time_change(int utc_time_delta, int gmt_offset_delta, bool dst_changed) {
  main_work_call_copy(prv_time_changed,
                      &(struct prv_time_change){
                        .utc_time_delta = utc_time_delta,
                        .gmt_offset_delta = gmt_offset_delta,
                        .dst_changed = dst_changed,
                      },
                      sizeof(struct prv_time_change));
}

static TimezoneInfo prv_get_timezone_info_from_data(TimezoneCBData *tz_data, time_t utc_time) {
  int region_id = -1;

  if (tz_data->region_name_len) {
    region_id =
        timezone_database_find_region_by_name(tz_data->region_name, tz_data->region_name_len);
  }

  if (region_id != -1) {
    // We have a valid region!
    TimezoneInfo tz_info;
    prv_clock_get_timezone_info_from_region_id(region_id, utc_time, &tz_info);
    return tz_info;
  }

  // Else, we couldn't find find the specified timezone.
#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE
  TimezoneInfo tz_info = {
    .dst_id = 0,
    .timezone_id = UNKNOWN_TIMEZONE_ID,
    .tm_gmtoff = tz_data->utc_offset_min * PBL_SEC_PER_MIN,
    .dst_start = 0,
    .dst_end = 0,
  };

  // I was hoping to fill the name with something like UTC-10 or UTC+4.25 but we only get 5 chars
  strncpy(tz_info.tm_zone, "N/A", PBL_TZ_LEN - 1);
  return tz_info;
#else
  return (TimezoneInfo){};
#endif
}

// Whether the RTC can hold t, so that the watch never runs on a time it can't keep.
static bool prv_is_time_settable(time_t t) {
  time_t min;
  time_t max;

  rtc_sync_get_range(&min, &max);
  if (t >= min && t <= max) {
    return true;
  }

  struct pbl_tm tm;
  pbl_gmtime_r(&t, &tm);
  PBL_LOG_WRN("Year %d out of the RTC's range, time not set", tm.tm_year + PBL_TM_YEAR_ORIGIN);
  return false;
}

// This routine is solely responsible for setting the time and/or timezone for
// the system RTC. After the time is changed, it generates an event for
// consumers interested in time changes
PBL_T_STATIC int prv_update_time_info_and_generate_event(time_t *t, TimezoneInfo *tz_info) {
  if (t && !prv_is_time_settable(*t)) {
    return -ERANGE;
  }

  int orig_gmt_offset = pbl_tz_gmtoff();
  time_t orig_utc_time = pbl_realtime();
  TimezoneInfo tz_adjust_info = {};

  if (clock_is_timezone_set()) { // We'll need to update timezone stamps.
    time_t tz_adjust_time;
    // Get the time that we need to adjust for.
    if (t) {
      tz_adjust_time = *t;
    } else {
      tz_adjust_time = orig_utc_time;
    }
    if (tz_info) { // Adjust the DST rule timestamps of the provided tz_info
      prv_update_dstrule_timestamps_by_dstzone_id(tz_info, tz_adjust_time);
    } else if (clock_get_timezone_region_id() != UNKNOWN_TIMEZONE_ID) {
      // If we have a timezone _actually_ set, update our own.
      int region_id = clock_get_timezone_region_id();
      prv_clock_get_timezone_info_from_region_id(region_id, tz_adjust_time, &tz_adjust_info);
      tz_info = &tz_adjust_info; // We need to set timezone info so point to the new info.
    }
  }

  // Note: update the timezone before setting the utc time. (If we set the utc
  // time first we could wind up accidentally applying the timezone correction
  // to that value in the case where no timezone data previously existed
  // ... such as a migration from legacy firmware or after the RTC backup
  // domain had completely powered down)
  if (tz_info) {
    prv_handle_timezone_set(tz_info);
  }

  if (t) {
    pbl_realtime_set(*t);
    rtc_sync_save();
  }

  int new_gmt_offset = pbl_tz_gmtoff();
  time_t new_utc_time = pbl_realtime();

  PBL_ANALYTICS_SET_SIGNED(utc_offset_s, new_gmt_offset);

  prv_put_time_change(prv_saturate_delta(new_utc_time - orig_utc_time),
                      new_gmt_offset - orig_gmt_offset, false);

  return 0;
}

static void prv_handle_set_utc_and_timezone_msg(TimezoneCBData *tz_data, time_t utc_time) {
  // Refused before anything changes; the phone gets no reply to a set either way.
  if (!clock_time_source_is_manual() && !prv_is_time_settable(utc_time)) {
    return;
  }

  TimezoneInfo tz_info = prv_get_timezone_info_from_data(tz_data, utc_time);
  shell_prefs_set_automatic_timezone_id(tz_info.timezone_id);
  if (clock_time_source_is_manual()) {
    // Manual time mode: ignore time set from phone entirely
    return;
  }
  if (clock_timezone_source_is_manual()) {
    prv_update_time_info_and_generate_event(&utc_time, nullptr);
  } else {
    prv_update_time_info_and_generate_event(&utc_time, &tz_info);
  }
}

static void prv_handle_set_time_msg(time_t new_time) {
  PBL_LOG_WRN("Mobile app calling deprecated API, time = %" PRIu32, (uint32_t)new_time);
  if (clock_time_source_is_manual()) {
    // Manual time mode: ignore time set from phone
    return;
  }
  if (clock_is_timezone_set()) {
    new_time = prv_migrate_local_time_to_UTC(new_time);
  }

  prv_update_time_info_and_generate_event(&new_time, nullptr);
}

[[maybe_unused]] static void clock_protocol_msg_callback(struct pbl_pp_session *session,
                                                         const uint8_t *data, size_t length) {
  char sub_command = *data++;

  switch (sub_command) {
    // Get time request:
    case 0x00: {
      const time_t t = pbl_realtime();

      if (pbl_pp_session_has_capability(session, PBL_PP_CAP_TIME64)) {
        // Send 64-bit get time response (0x06)
        uint8_t response[1 + sizeof(int64_t)] = {0x06};
        const uint64_t t64 = pbl_cpu_to_be64((uint64_t)t);
        memcpy(response + 1, &t64, sizeof(t64));
        pbl_pp_send(session, protocol_time_endpoint_id, response, sizeof(response),
                    PBL_PP_DEFAULT_TIMEOUT_MS);
      } else {
        // Send get time response (0x01), unsigned 32 bits
        uint8_t response[1 + sizeof(uint32_t)] = {0x01};
        const uint32_t t32 = pbl_cpu_to_be32((uint32_t)t);
        memcpy(response + 1, &t32, sizeof(t32));
        pbl_pp_send(session, protocol_time_endpoint_id, response, sizeof(response),
                    PBL_PP_DEFAULT_TIMEOUT_MS);
      }
      PBL_LOG_VERBOSE("protocol_time_callback called, responding with current time: %" PRId64,
                      (int64_t)t);
      break;
    }
    // Set time:
    case 0x02: {
      if (length < sizeof(uint8_t) + sizeof(uint32_t)) {
        PBL_LOG_WRN("Set time message invalid length");
        return;
      }
      time_t new_time = pbl_be32_to_cpu(*(uint32_t *)data);
      prv_handle_set_time_msg(new_time);
      break;
    }
    // Set timezone:
    case 0x03: {
      // Verify that the message length is correct
      const size_t header_size = offsetof(TimezoneCBData, region_name);
      if (length < sizeof(uint8_t) + header_size) {
        PBL_LOG_WRN("Set timezone message invalid length");
        return;
      }
      TimezoneCBData *timezone_data = (TimezoneCBData *)data;
      if (timezone_data->region_name_len < 0 ||
          timezone_data->region_name_len > TIMEZONE_NAME_LENGTH ||
          length != (sizeof(uint8_t) + header_size + timezone_data->region_name_len)) {
        PBL_LOG_WRN("Set timezone message invalid length");
        return;
      }

      timezone_data->utc_offset_min = pbl_be16_to_cpu(timezone_data->utc_offset_min);
      prv_handle_set_utc_and_timezone_msg(timezone_data, pbl_be32_to_cpu(timezone_data->utc_time));
      break;
    }
    // Set timezone, with a 64-bit time:
    case 0x05: {
      const size_t header_size = offsetof(TimezoneCBData64, region_name);
      if (length < sizeof(uint8_t) + header_size) {
        PBL_LOG_WRN("Set timezone message invalid length");
        return;
      }
      TimezoneCBData64 msg64 = {};
      memcpy(&msg64, data, PBL_MIN(sizeof(msg64), length - sizeof(uint8_t)));
      if (msg64.region_name_len < 0 || msg64.region_name_len > TIMEZONE_NAME_LENGTH ||
          length != (sizeof(uint8_t) + header_size + msg64.region_name_len)) {
        PBL_LOG_WRN("Set timezone message invalid length");
        return;
      }
      TimezoneCBData tz_data = {
        .utc_offset_min = pbl_be16_to_cpu(msg64.utc_offset_min),
        .region_name_len = msg64.region_name_len,
      };
      memcpy(tz_data.region_name, msg64.region_name, sizeof(tz_data.region_name));
      const int64_t utc_time = (int64_t)pbl_be64_to_cpu(msg64.utc_time);
      if (!PBL_PP_TIME64_VALID(utc_time)) {
        PBL_LOG_WRN("Set timezone message time out of range");
        return;
      }
      prv_handle_set_utc_and_timezone_msg(&tz_data, (time_t)utc_time);
      break;
    }
    // Request time: sent by the watch to ask the phone for its current time.
    // The phone should respond with a 0x03 (set UTC + timezone) message.
    // If the phone sends this to the watch, just ignore it.
    case 0x04:
      break;
    default:
      PBL_LOG_WRN("Invalid message received. First byte is %u", (uint8_t)sub_command);
      break;
  }
}

#ifdef CONFIG_SERVICE_CLOCK_ENDPOINT
PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_CLOCK, clock_protocol_msg_callback);
#endif

//! Runs once a minute. DST transitions and the top of the hour both land on minute boundaries.
PBL_T_STATIC void prv_watch_dst(struct pbl_work *work) {
  const bool is_dst = pbl_tz_is_dst(pbl_realtime());

#ifdef CONFIG_SERVICE_NOTIFICATIONS
  const time_t seconds_into_hour = pbl_tz_utc_to_local(pbl_realtime()) % PBL_SEC_PER_HOUR;
  if (s_hourly_chime_armed && alerts_should_vibrate_for_type(AlertOther) &&
      (seconds_into_hour < HOURLY_CHIME_GRACE_PERIOD_SECONDS)) {
    uint32_t vibe_id = vibe_score_info_get_resource_id(
        alerts_preferences_get_vibe_score_for_client(VibeClient_Hourly));
    VibeScore *score = vibe_score_create_with_resource_system(0, vibe_id);
    if (score) {
      vibe_score_do_vibe(score);
      vibe_score_destroy(score);
    }
  }
#endif

  if (is_dst != s_was_dst) {
    prv_put_time_change(0, 0, true);
    s_was_dst = is_dst;
  }
}

void clock_init(void) {
  rtc_sync_start();

  if (clock_is_timezone_set()) {
    TimezoneInfo tz_info;
    tz_storage_load(&tz_info);
    time_util_update_timezone(&tz_info, 0, 0);
  }
  pbl_wallclock_work_init(&s_dst_checker, prv_watch_dst);
  s_was_dst = pbl_tz_is_dst(pbl_realtime());
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  s_hourly_chime_armed = false;
#endif
  pbl_wallclock_work_start(&pbl_sys_workq_high, &s_dst_checker, 60, 1);
}

void clock_init_prev_dst(void) {
  if (clock_is_timezone_set()) {
    TimezoneInfo tz_info;
    tz_storage_load(&tz_info);
    prv_set_timezone(&tz_info);
  }
}

#ifdef CONFIG_SERVICE_NOTIFICATIONS
void clock_hourly_chime_arm(void) {
  s_hourly_chime_armed = true;
}
#endif

void clock_get_time_tm(struct pbl_tm *time_tm) {
  time_t t = pbl_realtime();

  pbl_localtime_r(&t, time_tm);
}

size_t clock_format_time(char *buffer, uint8_t size, int16_t hours, int16_t minutes,
                         bool add_space) {
  if (size == 0 || buffer == nullptr) {
    return 0;
  }

  bool is24h = clock_is_24h_style();
  if (is24h) {
    return snprintf(buffer, size, "%02u:%02u", pbl_time_display_hour(hours, true), minutes);
  }

  const struct lc_time_T *time_locale = time_locale_get();
  char am_pm[8];
  pbl_i18n_get_with_buffer(time_locale->am_pm_upcase[hours < 12 ? 0 : 1], am_pm, sizeof(am_pm));
  return snprintf(buffer, size, add_space ? "%u:%02u %s" : "%u:%02u%s",
                  pbl_time_display_hour(hours, false), minutes, am_pm);
}

size_t clock_copy_time_string_timestamp(char *buffer, uint8_t size, time_t timestamp) {
  struct pbl_tm time;
  sys_localtime_r(&timestamp, &time);
  return clock_format_time(buffer, size, time.tm_hour, time.tm_min, true);
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  time_t t = sys_get_time();
  struct pbl_tm time;
  sys_localtime_r(&t, &time);
  if (clock_is_24h_style()) {
    // Keep the SDK API's historical 24-hour format without a leading zero.
    if (buffer && size) {
      snprintf(buffer, size, "%u:%02u", time.tm_hour, time.tm_min);
    }
  } else {
    clock_format_time(buffer, size, time.tm_hour, time.tm_min, true);
  }
}

static size_t prv_format_time_tm(char *buffer, int buf_size, const char *format,
                                 const struct pbl_tm *time_tm) {
  const size_t ret_val = pbl_strftime_r(buffer, buf_size, pbl_i18n_get(format, buffer), time_tm);
  pbl_i18n_free(format, buffer);
  return ret_val;
}

static size_t prv_format_time(char *buffer, int buf_size, const char *format, time_t timestamp) {
  struct pbl_tm time_tm;
  pbl_localtime_r(&timestamp, &time_tm);
  return prv_format_time_tm(buffer, buf_size, format, &time_tm);
}

size_t clock_get_time_number(char *number_buffer, size_t number_buffer_size, time_t timestamp) {
  const size_t written = prv_format_time(
      number_buffer, number_buffer_size,
      (clock_is_24h_style() ? pbl_i18n_noop("%R") : pbl_i18n_noop("%l:%M")), timestamp);
  const char *number_buffer_ptr = string_strip_leading_whitespace(number_buffer);
  memmove(number_buffer, number_buffer_ptr,
          number_buffer_size - (number_buffer_ptr - number_buffer));
  return written - (number_buffer_ptr - number_buffer);
}

size_t clock_get_time_word(char *buffer, size_t buffer_size, time_t timestamp) {
  if (clock_is_24h_style()) {
    buffer[0] = '\0';
    return 0;
  } else {
    return prv_format_time(buffer, buffer_size, pbl_i18n_noop("%p"), timestamp);
  }
}

static void prv_copy_time_string_timestamp(char *number_buffer, uint8_t number_buffer_size,
                                           char *word_buffer, uint8_t word_buffer_size,
                                           time_t timestamp) {
  clock_get_time_number(number_buffer, number_buffer_size, timestamp);
  clock_get_time_word(word_buffer, word_buffer_size, timestamp);
}

static void prv_get_relative_all_day_string(char *buffer, int buffer_size, time_t timestamp) {
  time_t today = time_util_get_midnight_of(pbl_realtime());
  if (time_util_get_midnight_of(timestamp) == today) {
    pbl_i18n_get_with_buffer("Today", buffer, buffer_size);
  } else {
    pbl_i18n_get_with_buffer("All day", buffer, buffer_size);
  }
}

static void prv_copy_relative_time_string(char *number_buffer, uint8_t number_buffer_size,
                                          char *word_buffer, uint8_t word_buffer_size,
                                          time_t timestamp, time_t end_time) {
  time_t now = pbl_realtime();
  // average without overflows since time_t might be signed and now ~1.4 billion, so 2*now > INT_MAX
  time_t midtime = timestamp / 2 + end_time / 2;
  if (midtime > now) { // future
    time_t difference = timestamp - now;
    if (timestamp < now || difference < PBL_SEC_PER_MIN) {
      pbl_i18n_get_with_buffer("Now", word_buffer, word_buffer_size);
      strncpy(number_buffer, "", number_buffer_size);
    } else if (difference <= PBL_SEC_PER_HOUR) {
      snprintf(number_buffer, number_buffer_size, "%ld", (long)(difference / PBL_SEC_PER_MIN));
      pbl_i18n_get_with_buffer(" MIN. TO", word_buffer, word_buffer_size);
    } else {
      prv_copy_time_string_timestamp(number_buffer, number_buffer_size, word_buffer,
                                     word_buffer_size, timestamp);
    }
  } else { // past
    time_t difference = now - timestamp;
    if (now < timestamp || difference < PBL_SEC_PER_MIN) {
      pbl_i18n_get_with_buffer("Now", word_buffer, word_buffer_size);
      strncpy(number_buffer, "", number_buffer_size);
    } else {
      prv_copy_time_string_timestamp(number_buffer, number_buffer_size, word_buffer,
                                     word_buffer_size, timestamp);
    }
  }
}

// number: 10
// word: min to
void clock_get_event_relative_time_string(char *number_buffer, int number_buffer_size,
                                          char *word_buffer, int word_buffer_size, time_t timestamp,
                                          uint16_t duration, time_t current_day, bool all_day) {
  time_t end_time = timestamp + duration * PBL_SEC_PER_MIN;
  if (all_day) {
    // all day event, multiday or single day
    prv_get_relative_all_day_string(word_buffer, word_buffer_size, current_day);
    strncpy(number_buffer, "", number_buffer_size);
  } else if (time_util_get_midnight_of(timestamp) == current_day) {
    // first day of multiday event or only day
    prv_copy_relative_time_string(number_buffer, number_buffer_size, word_buffer, word_buffer_size,
                                  timestamp, end_time);
  } else if (time_util_get_midnight_of(end_time) == current_day) {
    // last day of multiday event
    prv_copy_relative_time_string(number_buffer, number_buffer_size, word_buffer, word_buffer_size,
                                  end_time, end_time);
  } else {
    // middle day of non-all day multiday event
    prv_get_relative_all_day_string(word_buffer, word_buffer_size, current_day);
    strncpy(number_buffer, "", number_buffer_size);
  }
}

PBL_SYSCALL(bool, clock_is_24h_style) {
  return shell_prefs_get_clock_24h_style();
}

void clock_set_24h_style(bool is_24h_style) {
  shell_prefs_set_clock_24h_style(is_24h_style);
}

PBL_SYSCALL(bool, clock_is_timezone_set) {
  return tz_storage_is_set();
}

bool clock_timezone_source_is_manual(void) {
  return shell_prefs_is_timezone_source_manual();
}

void clock_set_manual_timezone_source(bool manual) {
  shell_prefs_set_timezone_source_manual(manual);
}

bool clock_time_source_is_manual(void) {
  return shell_prefs_is_time_source_manual();
}

void clock_set_manual_time_source(bool manual) {
  shell_prefs_set_time_source_manual(manual);
}

void clock_request_time_from_phone(void) {
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (!session) {
    PBL_LOG_VERBOSE("No system session, cannot request time from phone");
    return;
  }

  // Send sub-command 0x04 (request time) to the phone.
  // The phone should respond with a 0x03 (set UTC + timezone) message.
  const uint8_t request[] = {0x04};
  pbl_pp_send(session, protocol_time_endpoint_id, request, sizeof(request),
              PBL_PP_DEFAULT_TIMEOUT_MS);
}

PBL_SYSCALL(time_t, clock_to_timestamp, (VAL, WeekDay, day), (VAL, int, hour), (VAL, int, minute)) {
  time_t t = sys_get_time();
  struct pbl_tm cal;
  sys_localtime_r(&t, &cal);

  if (day != TODAY) {
    // If difference between WeekDay and current day, always in the future
    day -= 1; // cal_wday is 0-6
    int day_offset = (day > cal.tm_wday) ? (day - cal.tm_wday) : (day - cal.tm_wday + 7);
    cal.tm_mday += day_offset; // normalized by mktime
  } else if ((hour < cal.tm_hour) || (hour == cal.tm_hour && minute <= cal.tm_min)) {
    // Always return a future timestamp, so if day was today, and
    // minutes and hours already occurred, just make it tomorrow
    cal.tm_mday++; // normalized by mktime
  }

  cal.tm_hour = hour;
  cal.tm_min = minute;
  cal.tm_sec = 0;
  cal.tm_gmtoff = pbl_tz_gmtoff();
  cal.tm_isdst = 0;

  t = pbl_mktime(&cal);
  if (pbl_tz_is_dst(t)) {
    t -= pbl_tz_dst_offset();
    if (!pbl_tz_is_dst(t)) {
      t = pbl_tz_dst_start();
    }
  }

  return t;
}

void clock_get_timezone_region(char *region_name, const size_t buffer_size) {
  if (!region_name) {
    return;
  }

  if (clock_is_timezone_set()) {
    int region_id = clock_get_timezone_region_id();
    if (region_id != UNKNOWN_TIMEZONE_ID) {
      timezone_database_load_region_name(region_id, region_name);
    } else {
      // Show something like UTC-4 or UTC-10.25
      // This will typically happen in the emulator when we know the UTC offset, but not
      // the timezone (fallback case).
      int gmt_offset_m = pbl_tz_gmtoff() / PBL_SEC_PER_MIN;
      int hour_offset = gmt_offset_m / PBL_MIN_PER_HOUR;

      char min_buf[4] = {};
      int min_offset_percent =
          ((PBL_ABS(gmt_offset_m) % PBL_MIN_PER_HOUR) * 100) / PBL_MIN_PER_HOUR;
      if (min_offset_percent) {
        snprintf(min_buf, sizeof(min_buf), ".%d", min_offset_percent);
      }
      snprintf(region_name, buffer_size, "UTC%+d%s", hour_offset, min_buf);
    }
  } else {
    strncpy(region_name, "---", buffer_size);
  }
}

int16_t clock_get_timezone_region_id(void) {
  TimezoneInfo tz_info;

  tz_storage_load(&tz_info);

  return tz_info.timezone_id;
}

void clock_timezone_clear(void) {
  tz_storage_clear();
}

const char *time_t_to_string(char *buffer, time_t t) {
  struct pbl_tm time;

  pbl_localtime_r(&t, &time);
  pbl_strftime_r(buffer, TIME_STRING_BUFFER_SIZE, "%c", &time);

  return buffer;
}

void clock_set_timezone_by_region_id(uint16_t region_id) {
  TimezoneInfo tz_info;
  prv_clock_get_timezone_info_from_region_id(region_id, pbl_realtime(), &tz_info);
  prv_update_time_info_and_generate_event(nullptr, &tz_info);
}

void clock_set_time(time_t utc_time) {
  prv_update_time_info_and_generate_event(&utc_time, nullptr);
}

time_t clock_get_max_settable_time(void) {
  time_t min;
  time_t max;

  rtc_sync_get_range(&min, &max);
  return PBL_MIN(max, (time_t)PBL_PP_TIME64_MAX);
}

void clock_get_friendly_date(char *buffer, int buf_size, time_t timestamp) {
  const time_t now = pbl_realtime();

  const time_t midnight = time_util_get_midnight_of(timestamp);
  const time_t today_midnight = time_util_get_midnight_of(now);

  if (midnight == today_midnight) {
    pbl_i18n_get_with_buffer("Today", buffer, buf_size);
  } else if (midnight == (today_midnight - PBL_SEC_PER_DAY)) {
    pbl_i18n_get_with_buffer("Yesterday", buffer, buf_size);
  } else if (midnight == (today_midnight + PBL_SEC_PER_DAY)) {
    pbl_i18n_get_with_buffer("Tomorrow", buffer, buf_size);
  } else if (midnight <= (today_midnight + (5 * PBL_SEC_PER_DAY))) {
    // Use weekday name up to 5 days in the future, aka "Sunday"
    prv_format_time(buffer, buf_size, pbl_i18n_noop("%A"), timestamp);
  } else {
    // Otherwise use "Month Day", aka "June 21"
    prv_format_time(buffer, buf_size, pbl_i18n_noop("%B %d"), timestamp);
  }
}

enum {
  RoundTypeHalfUp,
  RoundTypeHalfDown,
  RoundTypeAlwaysUp,
  RoundTypeAlwaysDown,
};

static time_t prv_round(time_t round_me, time_t multiple, int round_type) {
  switch (round_type) {
    case RoundTypeHalfDown:
      return ((round_me + multiple / 2 - 1) / multiple) * multiple;
    case RoundTypeAlwaysUp:
      return PBL_DIV_ROUND_UP(round_me, multiple) * multiple;
    case RoundTypeAlwaysDown:
      return (round_me / multiple) * multiple;
    case RoundTypeHalfUp:
    default:
      return ((round_me + multiple / 2) / multiple) * multiple;
  }
}

enum {
  FullStyleLower12h,
  FullStyleCapital12h,
  FullStyleLower24h,
  FullStyleCapital24h,
};

static void prv_clock_get_full_relative_time(char *buffer, int buf_size, time_t timestamp,
                                             bool capitalized, bool with_fulltime) {
  time_t today_midnight = time_util_get_midnight_of(pbl_realtime());
  time_t timestamp_midnight = time_util_get_midnight_of(timestamp);
  time_t yesterday_midnight = time_util_get_midnight_of(pbl_realtime() - PBL_SEC_PER_DAY);
  time_t last_week_midnight = time_util_get_midnight_of(pbl_realtime() - PBL_SEC_PER_WEEK);
  time_t next_week_midnight = time_util_get_midnight_of(pbl_realtime() + PBL_SEC_PER_WEEK);

  const char *time_fmt = nullptr;
  int style;
  if (clock_is_24h_style()) {
    if (capitalized) {
      style = FullStyleCapital24h;
    } else {
      style = FullStyleLower24h;
    }
  } else {
    if (capitalized) {
      style = FullStyleCapital12h;
    } else {
      style = FullStyleLower12h;
    }
  }

  if (timestamp_midnight == today_midnight) {
    switch (style) {
      case FullStyleLower12h:
      case FullStyleCapital12h:
        time_fmt = pbl_i18n_noop("%l:%M %p");
        break;
      case FullStyleLower24h:
      case FullStyleCapital24h:
        time_fmt = pbl_i18n_noop("%R");
        break;
    }
  } else if (timestamp_midnight == yesterday_midnight) {
    switch (style) {
      case FullStyleLower12h:
      case FullStyleCapital12h:
        if (with_fulltime) {
          time_fmt = pbl_i18n_noop("Yesterday, %l:%M %p");
        } else {
          time_fmt = pbl_i18n_noop("Yesterday");
        }
        break;
      case FullStyleLower24h:
      case FullStyleCapital24h:
        if (with_fulltime) {
          time_fmt = pbl_i18n_noop("Yesterday, %R");
        } else {
          time_fmt = pbl_i18n_noop("Yesterday");
        }
        break;
    }
  } else if (timestamp_midnight <= last_week_midnight || timestamp_midnight >= next_week_midnight) {
    switch (style) {
      case FullStyleLower12h:
      case FullStyleCapital12h:
        if (with_fulltime) {
          time_fmt = pbl_i18n_noop("%b %e, %l:%M %p");
        } else {
          time_fmt = pbl_i18n_noop("%B %e");
        }
        break;
      case FullStyleLower24h:
      case FullStyleCapital24h:
        if (with_fulltime) {
          time_fmt = pbl_i18n_noop("%b %e, %R");
        } else {
          time_fmt = pbl_i18n_noop("%B %e");
        }
        break;
    }
  } else {
    switch (style) {
      case FullStyleLower12h:
      case FullStyleCapital12h:
        if (with_fulltime) {
          time_fmt = pbl_i18n_noop("%a, %l:%M %p");
        } else {
          time_fmt = pbl_i18n_noop("%A");
        }
        break;
      case FullStyleLower24h:
      case FullStyleCapital24h:
        if (with_fulltime) {
          time_fmt = pbl_i18n_noop("%a, %R");
        } else {
          time_fmt = pbl_i18n_noop("%A");
        }
        break;
    }
  }
  prv_format_time(buffer, buf_size, time_fmt, timestamp);
}

static void prv_clock_get_relative_time_string(char *buffer, int buf_size, time_t timestamp,
                                               bool capitalized, int max_relative_hrs,
                                               bool with_fulltime) {
  time_t difference = pbl_realtime() - timestamp;

  time_t today_midnight = time_util_get_midnight_of(pbl_realtime());
  time_t timestamp_midnight = time_util_get_midnight_of(timestamp);

  if (today_midnight != timestamp_midnight) {
    prv_clock_get_full_relative_time(buffer, buf_size, timestamp, capitalized, with_fulltime);

  } else if (difference >= (PBL_SEC_PER_HOUR * max_relative_hrs)) {
    prv_clock_get_full_relative_time(buffer, buf_size, timestamp, capitalized, with_fulltime);

  } else if (difference >= PBL_SEC_PER_HOUR) {
    const int num_hrs = prv_round(difference, PBL_SEC_PER_HOUR, RoundTypeHalfUp) / PBL_SEC_PER_HOUR;

    const char *str_fmt;
    if (capitalized) {
      str_fmt = pbl_i18n_noop("%lu H AGO");
    } else if (num_hrs == 1) {
      str_fmt = pbl_i18n_noop("An hour ago");
    } else {
      str_fmt = pbl_i18n_noop("%lu hours ago");
    }
    snprintf(buffer, buf_size, pbl_i18n_get(str_fmt, buffer), num_hrs);

  } else if (difference >= PBL_SEC_PER_MIN) {
    const int num_minutes =
        prv_round(difference, PBL_SEC_PER_MIN, RoundTypeAlwaysDown) / PBL_SEC_PER_MIN;

    const char *str_fmt;
    if (capitalized) {
      str_fmt = pbl_i18n_noop("%lu MIN AGO");
    } else if (num_minutes == 1) {
      str_fmt = pbl_i18n_noop("%lu minute ago");
    } else {
      str_fmt = pbl_i18n_noop("%lu minutes ago");
    }
    snprintf(buffer, buf_size, pbl_i18n_get(str_fmt, buffer), num_minutes);

  } else if (difference >= 0) {
    strncpy(buffer, capitalized ? pbl_i18n_get("NOW", buffer) : pbl_i18n_get("Now", buffer),
            buf_size);

  } else if (difference >= -(PBL_SEC_PER_HOUR - PBL_SEC_PER_MIN)) {
    const int num_minutes =
        prv_round(-difference, PBL_SEC_PER_MIN, RoundTypeAlwaysUp) / PBL_SEC_PER_MIN;

    const char *str_fmt;
    if (capitalized) {
      str_fmt = pbl_i18n_noop("IN %lu MIN");
    } else if (num_minutes == 1) {
      str_fmt = pbl_i18n_noop("In %lu minute");
    } else {
      str_fmt = pbl_i18n_noop("In %lu minutes");
    }
    snprintf(buffer, buf_size, pbl_i18n_get(str_fmt, buffer), num_minutes);

  } else if (difference >= -(PBL_SEC_PER_HOUR * max_relative_hrs)) {
    const int num_hrs =
        prv_round(-difference, PBL_SEC_PER_HOUR, RoundTypeHalfDown) / PBL_SEC_PER_HOUR;

    const char *str_fmt;
    if (capitalized) {
      str_fmt = pbl_i18n_noop("IN %lu H");
    } else if (num_hrs == 1) {
      str_fmt = pbl_i18n_noop("In %lu hour");
    } else {
      str_fmt = pbl_i18n_noop("In %lu hours");
    }
    snprintf(buffer, buf_size, pbl_i18n_get(str_fmt, buffer), num_hrs);

  } else {
    prv_clock_get_full_relative_time(buffer, buf_size, timestamp, capitalized, with_fulltime);
  }
  pbl_i18n_free_all(buffer);
}

size_t clock_get_date(char *buffer, int buf_size, time_t timestamp) {
  return prv_format_time(buffer, buf_size, pbl_i18n_noop("%m/%d"), timestamp);
}

size_t clock_get_date_tm(char *buffer, int buf_size, const struct pbl_tm *time_tm) {
  return prv_format_time_tm(buffer, buf_size, pbl_i18n_noop("%m/%d"), time_tm);
}

size_t clock_get_day_date(char *buffer, int buf_size, time_t timestamp) {
  return prv_format_time(buffer, buf_size, pbl_i18n_noop("%d"), timestamp);
}

static size_t prv_clock_get_month_named_date(char *buffer, size_t buffer_size, time_t timestamp,
                                             bool abbrev) {
  const char *format = abbrev ? pbl_i18n_noop("%b ") : pbl_i18n_noop("%B ");
  const size_t month_size = prv_format_time(buffer, buffer_size, format, timestamp);
  char *day_buffer = buffer + month_size;
  const size_t day_buffer_size = buffer_size - month_size;
  size_t day_size = prv_format_time(day_buffer, day_buffer_size, pbl_i18n_noop("%e"), timestamp);
  const char *day_buffer_ptr = string_strip_leading_whitespace(day_buffer);
  memmove(day_buffer, day_buffer_ptr, day_buffer_size - (day_buffer_ptr - day_buffer));
  return month_size + day_size;
}

size_t clock_get_month_named_date(char *buffer, size_t buffer_size, time_t timestamp) {
  const bool abbrev = false;
  return prv_clock_get_month_named_date(buffer, buffer_size, timestamp, abbrev);
}

size_t clock_get_month_named_abbrev_date(char *buffer, size_t buffer_size, time_t timestamp) {
  const bool abbrev = true;
  return prv_clock_get_month_named_date(buffer, buffer_size, timestamp, abbrev);
}

void clock_get_since_time(char *buffer, int buf_size, time_t timestamp) {
  const time_t now = pbl_realtime();
  const time_t clamped_timestamp = PBL_MIN(now, timestamp);
  prv_clock_get_relative_time_string(buffer, buf_size, clamped_timestamp, false, PBL_HOUR_PER_DAY,
                                     true);
}

void clock_get_until_time(char *buffer, int buf_size, time_t timestamp, int max_relative_hrs) {
  prv_clock_get_relative_time_string(buffer, buf_size, timestamp, false, max_relative_hrs, true);
}

void clock_get_until_time_capitalized(char *buffer, int buf_size, time_t timestamp,
                                      int max_relative_hrs) {
  prv_clock_get_relative_time_string(buffer, buf_size, timestamp, true, max_relative_hrs, true);
}

void clock_get_until_time_without_fulltime(char *buffer, int buf_size, time_t timestamp,
                                           int max_relative_hrs) {
  prv_clock_get_relative_time_string(buffer, buf_size, timestamp, true, max_relative_hrs, false);
}

PBL_SYSCALL(void, sys_clock_get_timezone, (OUT_BUF, char *, timezone, TIMEZONE_NAME_LENGTH),
            (VAL, size_t, buffer_size)) {
  if (from_user) {
    buffer_size = PBL_MIN(buffer_size, TIMEZONE_NAME_LENGTH);
  }
  clock_get_timezone_region(timezone, buffer_size);
}

typedef struct daypart_message {
  const uint32_t hour_offset; // hours from 12am of current day
  const char *const message;  // text containing daypart
} daypart_message;

static const daypart_message daypart_messages[] = {
  {0, pbl_i18n_noop("this morning")},            // anything before 12pm of the current day
  {12, pbl_i18n_noop("this afternoon")},         // 12pm today
  {18, pbl_i18n_noop("this evening")},           // 6pm today
  {21, pbl_i18n_noop("tonight")},                // 9pm today
  {33, pbl_i18n_noop("tomorrow morning")},       // 9am tomorrow
  {36, pbl_i18n_noop("tomorrow afternoon")},     // 12pm tomorrow
  {42, pbl_i18n_noop("tomorrow evening")},       // 6pm tomorrow
  {45, pbl_i18n_noop("tomorrow night")},         // 9pm tomorrow
  {57, pbl_i18n_noop("the day after tomorrow")}, // starting 9am 2 days from now
  {72, pbl_i18n_noop("the day after tomorrow")}, // ends midnight 2 days from now
  {73, pbl_i18n_noop("the foreseeable future")}, // Catchall for beyond 3 days
};

//! Daypart string is used internally for battery popups
//! and is a minimum threshold, ie. "Powered 'til at least"...
const char *clock_get_relative_daypart_string(time_t current_timestamp,
                                              uint32_t hours_in_the_future) {
  struct pbl_tm current_tm;
  const char *message = nullptr;
  pbl_localtime_r(&current_timestamp, &current_tm);

  // Look for the furthest time in the future that we are "above"
  for (int i = PBL_ARRAY_SIZE(daypart_messages) - 1; i >= 0; i--) {
    if ((current_tm.tm_hour + hours_in_the_future) >= daypart_messages[i].hour_offset) {
      message = daypart_messages[i].message;
      break;
    }
  }
  return message;
}

void clock_hour_and_minute_add(int *hour, int *minute, int delta_minutes) {
  const int new_minutes =
      positive_modulo(*hour * PBL_MIN_PER_HOUR + *minute + delta_minutes, PBL_MIN_PER_DAY);
  *hour = new_minutes / PBL_MIN_PER_HOUR;
  *minute = new_minutes % PBL_MIN_PER_HOUR;
}

#ifdef CONFIG_SHELL
#include <pbl/shell/shell.h>

static int prv_cmd_set(const struct pbl_shell *sh, size_t argc, char **argv) {
  long long val;
  if (pbl_shell_strtoll(argv[1], &val) != 0 || !PBL_PP_TIME64_VALID(val)) {
    pbl_shell_error(sh, "invalid timestamp '%s'", argv[1]);
    return -EINVAL;
  }

  time_t t = val;
  const int ret = prv_update_time_info_and_generate_event(&t, nullptr);
  if (ret != 0) {
    pbl_shell_error(sh, "the RTC can't hold that time");
    return ret;
  }

  char time_buffer[TIME_STRING_BUFFER_SIZE];
  pbl_shell_print(sh, "Time is now <%s>", time_t_to_string(time_buffer, pbl_realtime()));
  return 0;
}

static int prv_cmd_tz_clear(const struct pbl_shell *sh, size_t argc, char **argv) {
  tz_storage_clear();
  time_util_update_timezone(&(TimezoneInfo){}, 0, 0);
  return 0;
}

#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE
static int prv_cmd_show(const struct pbl_shell *sh, size_t argc, char **argv) {
  time_t utc = pbl_realtime();
  if (argc > 1) {
    long long val;
    if (pbl_shell_strtoll(argv[1], &val) != 0 || !PBL_PP_TIME64_VALID(val)) {
      pbl_shell_error(sh, "invalid timestamp '%s'", argv[1]);
      return -EINVAL;
    }
    utc = val;
  }
  char region[TIMEZONE_NAME_LENGTH];
  clock_get_timezone_region(region, sizeof(region));

  pbl_shell_print(sh, "UTC: %" PRId64, (int64_t)utc);
  pbl_shell_print(sh, "Local: %" PRId64, (int64_t)pbl_tz_utc_to_local(utc));
  pbl_shell_print(sh, "Offset: %" PRIi32, pbl_tz_gmtoff());
  pbl_shell_print(sh, "DST: %d", pbl_tz_is_dst(utc));
  pbl_shell_print(sh, "Region: %s", clock_is_timezone_set() ? region : "");
  return 0;
}
#endif

PBL_SHELL_SUBCMD_SET_CREATE(sub_time);
PBL_SHELL_SUBCMD_ADD(sub_pebble, time, sub_time, "Time and timezone", nullptr, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_time, set, nullptr, "Set the time <unix_timestamp>", prv_cmd_set, 2, 0);
PBL_SHELL_SUBCMD_ADD(sub_time, tz_clear, nullptr, "Clear the timezone", prv_cmd_tz_clear, 0, 0);
#ifdef CONFIG_SERVICE_TIMEZONE_DATABASE
PBL_SHELL_SUBCMD_ADD(sub_time, show, nullptr, "Show the time and timezone [unix_timestamp]",
                     prv_cmd_show, 1, 1);
#endif
#endif
