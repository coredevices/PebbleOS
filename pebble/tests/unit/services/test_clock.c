/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/i18n/i18n.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/session.h>

#include <pbl_test.h>
#include <pebble/resource/resource.h>
#include <pebble/services/clock.h>
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/timezone_database.h>
#include <pebble/services/vibes/vibe_score.h>
#include <pebble/services/wakeup.h>
#include <pebble/shell/prefs.h>
#include <resource/resource_ids.auto.h>
#include <resource/resource_version.auto.h>

// Fixture
////////////////////////////////////////////////////////////////
#include <support/fixtures/load_test_resources.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <services/clock/tz_storage.h>

// Stubs
////////////////////////////////////
#include <pbl/kernel/timezone.h>
#include <pbl/util/units.h>

#include <pebble/services/time.h>

static bool s_prefs_24h_style;
static bool s_timezone_source_manual;
static bool s_time_source_manual;
static int16_t s_automatic_timezone_id = -1;
static struct pbl_pp_session *s_system_session = (struct pbl_pp_session *)1;
static uint8_t s_sent[16];
static size_t s_sent_len;
static uint16_t s_sent_endpoint;
static int s_send_count;

#define TIMEZONE_FIXTURE_PATH "timezones"
#define OS_FIXTURE_PATH       PBL_TEST_FIXTURE_PATH "../../../../../tests/unit/support/fixtures/"

// Setup
/////////////////////////
// The RTC holds times before this one, 0 for any.
static time_t s_rtc_limit;

void rtc_sync_get_range(time_t *min, time_t *max) {
  *min = 0;
  *max = (s_rtc_limit != 0) ? s_rtc_limit - 1 : INT64_MAX;
}

PBL_TEST_SETUP(clock) {
  s_rtc_limit = 0;
  s_timezone_source_manual = false;
  s_time_source_manual = false;
  s_automatic_timezone_id = -1;
  s_system_session = (struct pbl_pp_session *)1;
  s_send_count = 0;
  s_sent_len = 0;
  // Setup resources
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME, false);
  resource_init();
}

extern int prv_update_time_info_and_generate_event(time_t *t, TimezoneInfo *tz_info);
extern void prv_watch_dst(struct pbl_work *work);
extern const struct pbl_pp_endpoint pbl_pp_endpoint_0x000b;

// Hourly chime instrumentation
//////////////////////////////
static bool s_should_vibrate;
static int s_vibe_create_count;

bool alerts_should_vibrate_for_type(AlertType type) {
  return s_should_vibrate;
}

VibeScore *vibe_score_create_with_resource_system(ResAppNum app_num, uint32_t resource_id) {
  s_vibe_create_count++;
  return nullptr;
}

void vibe_score_do_vibe(VibeScore *score) {
}

void vibe_score_destroy(VibeScore *score) {
}

static void prv_clock_reset(int32_t gmtoff) {
  TimezoneInfo tzinfo = {};
  tzinfo.dst_id = 0;
  tzinfo.dst_start = tzinfo.dst_end = 0;
  tzinfo.tm_gmtoff = gmtoff;
  tzinfo.timezone_id = 0;
  tz_storage_save(&tzinfo);
  clock_init();
  clock_set_24h_style(false);
}
static void prv_set_current_time(struct pbl_tm new_time) {
  time_t secs = pbl_mktime(&new_time);
  pbl_realtime_set(secs);
}

// Fakes
///////////////////////////
bool shell_prefs_get_clock_24h_style(void) {
  return s_prefs_24h_style;
}
void shell_prefs_set_clock_24h_style(bool is_24h_style) {
  s_prefs_24h_style = is_24h_style;
}
bool shell_prefs_is_timezone_source_manual(void) {
  return s_timezone_source_manual;
}
void shell_prefs_set_timezone_source_manual(bool manual) {
  s_timezone_source_manual = manual;
}
bool shell_prefs_is_time_source_manual(void) {
  return s_time_source_manual;
}
void shell_prefs_set_time_source_manual(bool manual) {
  s_time_source_manual = manual;
}
int16_t shell_prefs_get_automatic_timezone_id(void) {
  return s_automatic_timezone_id;
}
void shell_prefs_set_automatic_timezone_id(int16_t timezone_id) {
  s_automatic_timezone_id = timezone_id;
}

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_system_session;
}

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  s_send_count++;
  s_sent_endpoint = endpoint_id;
  s_sent_len = length;
  memcpy(s_sent, data, length < sizeof(s_sent) ? length : sizeof(s_sent));
  return 0;
}
bool shell_prefs_get_language_english(void) {
  return false;
}
void shell_prefs_set_language_english(bool english) {
}
ShellLanguage shell_prefs_get_language(void) {
  return ShellLanguageInstalledPack;
}
void shell_prefs_set_language(ShellLanguage language) {
}
void sys_localtime_r(time_t const *t, struct pbl_tm *lcltime) {
  pbl_localtime_r(t, lcltime);
}
void sys_gmtime_r(time_t const *t, struct pbl_tm *lcltime) {
  pbl_gmtime_r(t, lcltime);
}
void main_work_call(void (*callback)(void *data), void *data) {
  callback(data);
}

// Time changes, applied on Main
static int s_num_time_changes;
static uint32_t s_launcher_panic_error;
static int s_num_alarm_clock_changes;
static int s_num_wakeup_significant_changes;
static int s_num_wakeup_changes;
static int s_num_dnd_clock_changes;
static int s_num_light_clock_changes;
static int s_num_services_time_changes;
static int s_num_cron_corrections;
static int s_num_cron_changes;
static int32_t s_cron_utc_time_delta;
static int32_t s_cron_gmt_offset_delta;
static bool s_cron_dst_changed;

void main_work_call_copy(pbl_work_call_fn_t fn, const void *data, size_t size) {
  s_num_time_changes++;
  fn((void *)data);
}
uint32_t launcher_panic_get_current_error(void) {
  return s_launcher_panic_error;
}
void alarm_handle_clock_change(void) {
  s_num_alarm_clock_changes++;
}
void wakeup_handle_significant_clock_change(void) {
  s_num_wakeup_significant_changes++;
}
void wakeup_handle_clock_change(void) {
  s_num_wakeup_changes++;
}
void do_not_disturb_handle_clock_change(void) {
  s_num_dnd_clock_changes++;
}
void light_handle_clock_change(void) {
  s_num_light_clock_changes++;
}
void services_normal_handle_time_change(void) {
  s_num_services_time_changes++;
}
void pbl_cron_handle_clock_correction(void) {
  s_num_cron_corrections++;
}
void pbl_cron_handle_clock_change(int32_t utc_time_delta, int32_t gmt_offset_delta,
                                  bool dst_changed) {
  s_num_cron_changes++;
  s_cron_utc_time_delta = utc_time_delta;
  s_cron_gmt_offset_delta = gmt_offset_delta;
  s_cron_dst_changed = dst_changed;
}

static void prv_reset_time_changes(void) {
  s_num_time_changes = 0;
  s_launcher_panic_error = 0;
  s_num_alarm_clock_changes = 0;
  s_num_wakeup_significant_changes = 0;
  s_num_wakeup_changes = 0;
  s_num_dnd_clock_changes = 0;
  s_num_light_clock_changes = 0;
  s_num_services_time_changes = 0;
  s_num_cron_corrections = 0;
  s_num_cron_changes = 0;
  s_cron_utc_time_delta = 0;
  s_cron_gmt_offset_delta = 0;
  s_cron_dst_changed = false;
}

// Tests
///////////////////////////

// The chime must not touch resources before initialization finishes.
PBL_TEST(clock, hourly_chime_waits_for_resources_after_boot) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  pbl_realtime_set(1262304000); // 2010-01-01 00:00:00 UTC, divisible by 3600
  clock_init();

  s_should_vibrate = true;
  s_vibe_create_count = 0;

  // A callback before resources are ready must not create a vibe score.
  prv_watch_dst(nullptr);
  pbl_test_assert_eq(s_vibe_create_count, 0);

  // Once resources are ready, the same minute may chime normally.
  clock_hourly_chime_arm();
  prv_watch_dst(nullptr);
  pbl_test_assert_eq(s_vibe_create_count, 1);
}

PBL_TEST(clock, hourly_chime_first_minute_boundary_after_boot) {
  static const time_t hour_timestamp = 1262304000 + PBL_SEC_PER_HOUR;
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  pbl_realtime_set(hour_timestamp - 20);
  clock_init();

  s_should_vibrate = true;
  s_vibe_create_count = 0;
  clock_hourly_chime_arm();

  pbl_realtime_set(hour_timestamp + 1);
  prv_watch_dst(nullptr);
  pbl_test_assert_eq(s_vibe_create_count, 1);
}

PBL_TEST(clock, hourly_chime_only_on_the_hour) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  pbl_realtime_set(1262304000);
  clock_init();

  s_should_vibrate = true;
  s_vibe_create_count = 0;

  clock_hourly_chime_arm();
  pbl_test_assert_eq(s_vibe_create_count, 0);

  pbl_realtime_set(1262304000 + PBL_SEC_PER_MIN + 42); // not near the hour
  prv_watch_dst(nullptr);
  pbl_test_assert_eq(s_vibe_create_count, 0);

  pbl_realtime_set(1262304000 + PBL_SEC_PER_HOUR); // top of the hour
  prv_watch_dst(nullptr);
  pbl_test_assert_eq(s_vibe_create_count, 1);
}

PBL_TEST(clock, hourly_chime_ignores_clock_adjustment_into_first_minute) {
  static const time_t hour_timestamp = 1262304000 + PBL_SEC_PER_HOUR;
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  pbl_realtime_set(hour_timestamp - PBL_SEC_PER_MIN);
  clock_init();

  s_should_vibrate = true;
  s_vibe_create_count = 0;
  clock_hourly_chime_arm();

  pbl_realtime_set(hour_timestamp + 42);
  prv_watch_dst(nullptr);
  pbl_test_assert_eq(s_vibe_create_count, 0);
}

PBL_TEST(clock, hourly_chime_respects_vibrate_setting) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  pbl_realtime_set(1262304000);
  clock_init();

  s_should_vibrate = false;
  s_vibe_create_count = 0;

  clock_hourly_chime_arm();
  prv_watch_dst(nullptr); // on the hour but vibing disabled
  pbl_test_assert_eq(s_vibe_create_count, 0);
}

PBL_TEST(clock, basic_no_timezone_set_time) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  clock_init();

  static const time_t jan1st_noon_2005 = 1104580800;
  clock_set_time(jan1st_noon_2005);
  pbl_test_assert_eq(pbl_realtime(), jan1st_noon_2005);
}

PBL_TEST(clock, jump_of_2_pow_32_is_significant) {
  fake_rtc_init(0, 1700000000);
  tz_storage_clear();
  clock_init();
  prv_reset_time_changes();

  // Same low 32 bits, plus 5 s: saturated, not a 5 s correction
  time_t t = 1700000000LL + (1LL << 32) + 5;
  prv_update_time_info_and_generate_event(&t, nullptr);
  pbl_test_assert_eq(s_num_alarm_clock_changes, 1);
  pbl_test_assert_eq(s_num_cron_corrections, 0);
  pbl_test_assert_eq(s_cron_utc_time_delta, INT32_MAX);

  t = 1700000000;
  prv_update_time_info_and_generate_event(&t, nullptr);
  pbl_test_assert_eq(s_cron_utc_time_delta, -INT32_MAX);
}

PBL_TEST(clock, basic_timezone_gmtoffset) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();

  static const time_t jan1st_noon_2005 = 1104580800;
  static const int32_t min_gmtoff = -12 * PBL_SEC_PER_HOUR;
  static const int32_t max_gmtoff = 12 * PBL_SEC_PER_HOUR;
  static const int32_t gmtoff_slide = PBL_SEC_PER_MIN;

  TimezoneInfo tzinfo = {};
  strcpy(tzinfo.tm_zone, "UNK");
  tzinfo.dst_id = 0;
  tzinfo.dst_start = tzinfo.dst_end = 0;
  tzinfo.timezone_id = -1;
  for (int32_t gmtoff = min_gmtoff; gmtoff <= max_gmtoff; gmtoff += gmtoff_slide) {
    prv_clock_reset(0);

    tzinfo.tm_gmtoff = gmtoff;
    tz_storage_save(&tzinfo);
    clock_init();
    clock_set_time(jan1st_noon_2005);
    pbl_test_assert_eq(pbl_realtime(), jan1st_noon_2005);
    pbl_test_assert_eq(pbl_tz_utc_to_local(pbl_realtime()), jan1st_noon_2005 + gmtoff);
  }
}

PBL_TEST(clock, basic_timezone_dst) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();

  static const time_t jan1st_noon_2005 = 1104580800;
  static const int32_t min_dstoff = -12 * PBL_SEC_PER_HOUR;
  static const int32_t max_dstoff = 12 * PBL_SEC_PER_HOUR;
  static const int32_t dstoff_slide = PBL_SEC_PER_MIN;
  static const int32_t dstrange = PBL_SEC_PER_HOUR;
  TimezoneInfo tzinfo = {};
  strcpy(tzinfo.tm_zone, "UNK");
  tzinfo.dst_id = 0;
  tzinfo.tm_gmtoff = 0;
  tzinfo.timezone_id = -1;
  for (int32_t dstoff = min_dstoff; dstoff <= max_dstoff; dstoff += dstoff_slide) {
    prv_clock_reset(0);

    tzinfo.dst_start = dstoff;
    tzinfo.dst_end = tzinfo.dst_start + dstrange;
    tz_storage_save(&tzinfo);
    clock_init();
    clock_set_time(jan1st_noon_2005);
    pbl_test_assert_eq(pbl_realtime(), jan1st_noon_2005);
    if (tzinfo.dst_start <= pbl_realtime() && pbl_realtime() < tzinfo.dst_end) {
      pbl_test_assert_eq(pbl_tz_utc_to_local(pbl_realtime()),
                         jan1st_noon_2005 + pbl_tz_dst_offset());
    } else {
      pbl_test_assert_eq(pbl_tz_utc_to_local(pbl_realtime()), jan1st_noon_2005);
    }
  }
}

#define DST_ID_COUNT 36
static const time_t s_dst_correct_values[DST_ID_COUNT][3] = {
  /* No DST: 0 ~ 0, GMT+0 */
  [0] = {0, 0, 0},
  /* AN (New South Wales) [Australia/Sydney]
  Rule  AN  2008  max - Apr Sun>=1  2:00s 0 S
  Rule  AN  2008  max - Oct Sun>=1  2:00s 1:00  D
   Oct  4th 2014 16:00 UTC ~ Apr  4th 2015 16:00 UTC, GMT+10 */
  [1] = {1412438400, 1428163200, 10 * PBL_SEC_PER_HOUR},
  /* AS (South Australia) [Australia/Adelaide]
  Rule  AS  2008  max - Apr Sun>=1  2:00s 0 S
  Rule  AS  2008  max - Oct Sun>=1  2:00s 1:00  D
   Oct  4th 2014 16:30 UTC ~ Apr  4th 2015 16:30 UTC, GMT+9.5 */
  [2] = {1412440200, 1428165000, 9.5 * PBL_SEC_PER_HOUR},
  /* AT (Tasmania) [Australia/Hobart]
  Rule  AT  2008  max - Apr Sun>=1  2:00s 0 S
  Rule  AT  2001  max - Oct Sun>=1  2:00s 1:00  D
   Oct  4th 2014 16:00 UTC ~ Apr  4th 2015 16:00 UTC, GMT+10 */
  [3] = {1412438400, 1428163200, 10 * PBL_SEC_PER_HOUR},
  /* AV (Victoria) [Australia/Melbourne]
  Rule  AV  2008  max - Apr Sun>=1  2:00s 0 S
  Rule  AV  2008  max - Oct Sun>=1  2:00s 1:00  D
   Oct  4th 2014 16:00 UTC ~ Apr  4th 2015 16:00 UTC, GMT+10 */
  [4] = {1412438400, 1428163200, 10 * PBL_SEC_PER_HOUR},

  /* Azer (Azerbaijan) [Asia/Baku]
   * Azerbaijan has abandoned DST */
  [5] = {0, 0, 4 * PBL_SEC_PER_HOUR},

  /* Brazil (Brazil) [America/Sao_Paulo]
  Rule  Brazil  2008  max - Oct Sun>=15 0:00  1:00  S
  *Rule  Brazil  2012  only  - Feb Sun>=22 0:00  0 -
  *Rule  Brazil  2013  2014  - Feb Sun>=15 0:00  0 -
  * THESE TWO RULES REPEAT FROM NOW ONWARDS
  * Chile abandoned DST in 2017. */
  [6] = {0, 0, -3 * PBL_SEC_PER_HOUR},

  /* C-Eur (Central Europe) [Nowhere actually uses this anymore lol]
  Rule  C-Eur 1981  max - Mar lastSun  2:00s  1:00  S
  Rule  C-Eur 1996  max - Oct lastSun  2:00s  0 -
  * For all intents and purposes, this is the same as EU.
   Mar 29th 2015 01:00 UTC ~ Oct 25th 2015 01:00 UTC, GMT+1 */
  [7] = {1427590800, 1445734800, 1 * PBL_SEC_PER_HOUR},

  /* Canada (Canada) [America/Toronto]
  Rule  Canada  2007  max - Mar Sun>=8  2:00  1:00  D
  Rule  Canada  2007  max - Nov Sun>=1  2:00  0 S
   Mar  8th 2015 07:00 UTC ~ Nov  1st 2015 06:00 UTC, GMT-5 */
  [8] = {1425798000, 1446357600, -5 * PBL_SEC_PER_HOUR},

  /* Chatham (Chatham) [Pacific/Chatham]
  Rule  Chatham 2007  max - Sep lastSun 2:45s 1:00  D
  Rule  Chatham 2008  max - Apr Sun>=1  2:45s 0 S
   Sep 27th 2014 14:00 UTC ~ Apr  4th 2015 14:00 UTC, GMT+12.75 */
  [9] = {1411826400, 1428156000, 12.75 * PBL_SEC_PER_HOUR},

  /* ChileAQ (Chile Antarctica Bases) [Antarctica/Palmer]
  Rule  Chile 2012  max - Apr Sun>=23 3:00u 0 -
  Rule  Chile 2012  max - Sep Sun>=2  4:00u 1:00  S
  * ChileAQ is literally the same as Chile now.
  * From Chile: Actually, Chile no longer observes DST, so this is no longer used.
   Sep  7th 2014 04:00 UTC ~ Apr 26th 2015 03:00 UTC, GMT-4 */
  [10] = {0, 0, -4 * PBL_SEC_PER_HOUR},

  /* Cuba (Cuba) [America/Havana]
  Rule  Cuba  2012  max - Nov Sun>=1  0:00s 0 S
  Rule  Cuba  2013  max - Mar Sun>=8  0:00s 1:00  D
   Mar  8th 2015 05:00 UTC ~ Nov  1st 2015 05:00 UTC, GMT-5 */
  [11] = {1425790800, 1446354000, -5 * PBL_SEC_PER_HOUR},

  /* E-Eur (Eastern Europe) [Nowhere actually uses this anymore lol] [Europe/Sofia]
  Rule  E-Eur 1981  max - Mar lastSun  0:00 1:00  S
  Rule  E-Eur 1996  max - Oct lastSun  0:00 0 -
  * Similarly to C-Eur, this is no longer used, but this is actually different from EU.
   Mar 28th 2015 22:00 UTC ~ Oct 25th 2015 21:00 UTC, GMT+2 */
  [12] = {1427580000, 1445720400, 2 * PBL_SEC_PER_HOUR},

  /* E-EurAsia (Georgia) [Nowhere actually uses this anymore lol] [Asia/Tbilisi]
  Rule E-EurAsia  1981  max - Mar lastSun  0:00 1:00  S
  Rule E-EurAsia  1996  max - Oct lastSun  0:00 0 -
  * Georgia gave up this time zone in 2005, and gave up DST entirely in 2006.
   Mar 28th 2015 20:00 UTC ~ Oct 24th 2015 19:00 UTC, GMT+4 */
  [13] = {1427572800, 1445713200, 4 * PBL_SEC_PER_HOUR},

  /* EU (Europe) [Europe/Tirane]
  Rule  EU  1981  max - Mar lastSun  1:00u  1:00  S
  Rule  EU  1996  max - Oct lastSun  1:00u  0 -
   Mar 29th 2015 01:00 UTC ~ Oct 25th 2015 01:00 UTC, GMT+1 */
  [14] = {1427590800, 1445734800, 1 * PBL_SEC_PER_HOUR},

  /* EUAsia (Europish Asia) [Asia/Nicosia]
  Rule  EUAsia  1981  max - Mar lastSun  1:00u  1:00  S
  Rule  EUAsia  1996  max - Oct lastSun  1:00u  0 -
  * This is literally the same as EU now.
   Mar 29th 2015 01:00 UTC ~ Oct 25th 2015 01:00 UTC, GMT+2 */
  [15] = {1427590800, 1445734800, 2 * PBL_SEC_PER_HOUR},

  /* Egypt (Egypt) [Africa/Cairo]
   * Egypt re-enacted DST in 2023.
   Apr 24th 2015 22:00 UTC ~ Oct 30th 2015 22:00 UTC, GMT+2 */
  [16] = {1429826400, 1446152400, 2 * PBL_SEC_PER_HOUR},

  /* Fiji (Fiji Islands) [Pacific/Fiji]
  Rule  Fiji  2014  max - Nov Sun>=1  2:00  1:00  S
  Rule  Fiji  2015  max - Jan Sun>=18 3:00  0 -
  * Fiji abandoned DST in 2021. */
  [17] = {0, 0, 12 * PBL_SEC_PER_HOUR},

  /* Haiti (Haiti) [America/Port-au-Prince]
   * Haiti re-enacted DST in 2017.
   Mar  8th 2015 07:00 UTC ~ Nov  1st 2015 06:00 UTC, GMT-5 */
  [18] = {1425798000, 1446357600, -5 * PBL_SEC_PER_HOUR},

  /* Jordan (Jordan) [Asia/Amman]
  Rule  Jordan  2014  max - Mar lastThu 24:00 1:00  S
  Rule  Jordan  2014  max - Oct lastFri 0:00s 0 -
  * Jordan abandoned DST in 2022. */
  [19] = {0, 0, 2 * PBL_SEC_PER_HOUR},

  /* LH (Lord Howe Island) [Australia/Lord_Howe]
  Rule  LH  2008  max - Apr Sun>=1  2:00  0 S
  Rule  LH  2008  max - Oct Sun>=1  2:00  0:30  D
   Oct  4th 2014 15:30 UTC ~ Apr  4th 2015 15:00 UTC, GMT+10.5 */
  [20] = {1412436600, 1428159600, 10.5 * PBL_SEC_PER_HOUR},

  /* Lebanon (Lebanon) [Asia/Beirut]
  Rule  Lebanon 1993  max - Mar lastSun 0:00  1:00  S
  Rule  Lebanon 1999  max - Oct lastSun 0:00  0 -
   Mar 28th 2015 22:00 UTC ~ Oct 24th 2015 21:00 UTC, GMT+2 */
  [21] = {1427580000, 1445720400, 2 * PBL_SEC_PER_HOUR},

  /* Mexico (Mexico) [America/Mexico_City]
  Rule  Mexico  2002  max - Apr Sun>=1  2:00  1:00  D
  Rule  Mexico  2002  max - Oct lastSun 2:00  0 S
  * Mexico abandoned DST in 2022. */
  [22] = {0, 0, -6 * PBL_SEC_PER_HOUR},

  /* Morocco (Morocco) [Africa/Casablanca]
  Rule  Azer  1997  max - Mar lastSun  4:00 1:00  S
  Rule  Azer  1997  max - Oct lastSun  5:00 0 -
  * TODO:
  * At least as insane as Egypt, without the possibility of parole.
  * Morocco's DST rules now keep it on permanent +1 with brief Ramadan
  * pauses; the simple per-year start/end model no longer applies. */
  [23] = {0, 0, 0 * PBL_SEC_PER_HOUR},

  /* NZ (New Zealand) [Pacific/Auckland]
  Rule  NZ  2007  max - Sep lastSun 2:00s 1:00  D
  Rule  NZ  2008  max - Apr Sun>=1  2:00s 0 S
   Sep 27th 2014 14:00 UTC ~ Apr  4th 2015 14:00 UTC, GMT+12 */
  [24] = {1411826400, 1428156000, 12 * PBL_SEC_PER_HOUR},

  /* Namibia (Namibia) [Africa/Windhoek]
  Rule  Namibia 1994  max - Sep Sun>=1  2:00  1:00  S
  Rule  Namibia 1995  max - Apr Sun>=1  2:00  0 -
  * Namibia abandoned DST in 2017. */
  [25] = {0, 0, 1 * PBL_SEC_PER_HOUR},

  /* Palestine (Gaza/West Bank) [Asia/Gaza]
  Rule Palestine  2016    max -   Mar lastSat 1:00    1:00    S
  Rule Palestine  2016    max -   Oct lastSat 1:00    0   -
  * Palestine's DST schedule now follows year-by-year exceptions and
  * the static-rule model no longer matches. */
  [26] = {0, 0, 2 * PBL_SEC_PER_HOUR},

  /* Para (Paraguay) [America/Asuncion]
  Rule  Para  2010  max - Oct Sun>=1  0:00  1:00  S
  Rule  Para  2013  max - Mar Sun>=22 0:00  0 -
  * Paraguay abandoned DST in 2024. */
  [27] = {0, 0, -4 * PBL_SEC_PER_HOUR},

  /* RussiaAsia (Some Asian Russian areas) [Nowhere uses this anymore] [Asia/Yerevan]
  Rule RussiaAsia 1993  max - Mar lastSun  2:00s  1:00  S
  Rule RussiaAsia 1996  max - Oct lastSun  2:00s  0 -
  * Armenia gave this up in 2012
   Mar 28th 2015 22:00 UTC ~ Oct 24th 2015 22:00 UTC, GMT+4 */
  [28] = {0, 0, 4 * PBL_SEC_PER_HOUR},

  /* Syria (Syria) [Asia/Damascus]
  Rule  Syria 2012  max - Mar lastFri 0:00  1:00  S
  Rule  Syria 2009  max - Oct lastFri 0:00  0 -
  * Syria abandoned DST in 2022. */
  [29] = {0, 0, 2 * PBL_SEC_PER_HOUR},

  /* Thule (Thule Air Base) [America/Thule]
  Rule  Thule 2007  max - Mar Sun>=8  2:00  1:00  D
  Rule  Thule 2007  max - Nov Sun>=1  2:00  0 S
   Mar  8th 2015 06:00 UTC ~ Nov  1st 2015 05:00 UTC, GMT-4 */
  [30] = {1425794400, 1446354000, -4 * PBL_SEC_PER_HOUR},

  /* US (United States) [America/Los_Angeles]
  Rule  US  2007  max - Mar Sun>=8  2:00  1:00  D
  Rule  US  2007  max - Nov Sun>=1  2:00  0 S
   Mar  8th 2015 10:00 UTC ~ Nov  1st 2015 09:00 UTC, GMT-8 */
  [31] = {1425808800, 1446368400, -8 * PBL_SEC_PER_HOUR},

  /* Uruguay (Uruguay) [America/Montevideo]
   * Uruguay has abandoned DST */
  [32] = {0, 0, -3 * PBL_SEC_PER_HOUR},

  /* W-Eur (Western Europe) [Nowhere uses this anymore] [Europe/Lisbon]
  Rule  W-Eur 1981  max - Mar lastSun  1:00s  1:00  S
  Rule  W-Eur 1996  max - Oct lastSun  1:00s  0 -
  * Similarly to C-Eur, this is no longer used, but this is actually different from EU.
   Mar 29th 2015 00:00 UTC ~ Oct 25th 2015 01:00 UTC, GMT+0 */
  [33] = {1427590800, 1445734800, 0 * PBL_SEC_PER_HOUR},

  /* WS (Western Samoa) [Pacific/Apia]
  Rule  WS  2012  max - Apr Sun>=1  4:00  0 S
  Rule  WS  2012  max - Sep lastSun 3:00  1 D
  * Western Samoa abandoned DST in 2021. */
  [34] = {0, 0, 13 * PBL_SEC_PER_HOUR},

  /* Zion (Israel) [Asia/Jerusalem]
  Rule  Zion  2013  max - Mar Fri>=23 2:00  1:00  D
  Rule  Zion  2013  max - Oct lastSun 2:00  0 S
   Mar 27th 2015 00:00 UTC ~ Oct 24th 2015 23:00 UTC, GMT+2 */
  [35] = {1427414400, 1445727600, 2 * PBL_SEC_PER_HOUR},
};

void prv_update_dstrule_timestamps_by_dstzone_id(TimezoneInfo *tz_info, time_t utc_time);

PBL_TEST(clock, dstzone_rule_check) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();
  clock_init();

  static const time_t jan1st_noon_2015 = 1420113600;

  for (int dstid = 0; dstid < DST_ID_COUNT; dstid++) {
    TimezoneInfo tz_info = {.dst_id = dstid, .tm_gmtoff = s_dst_correct_values[dstid][2]};

    prv_update_dstrule_timestamps_by_dstzone_id(&tz_info, jan1st_noon_2015);

    if (tz_info.dst_start != s_dst_correct_values[dstid][0]) {
      printf("start [%d] tz_info: %ld s_dst_correct_values: %ld\n", dstid, tz_info.dst_start,
             s_dst_correct_values[dstid][0]);
    }
    if (tz_info.dst_end != s_dst_correct_values[dstid][1]) {
      printf("  end [%d] tz_info: %ld s_dst_correct_values: %ld\n", dstid, tz_info.dst_end,
             s_dst_correct_values[dstid][1]);
    }

    pbl_test_check(tz_info.dst_start == s_dst_correct_values[dstid][0]);
    pbl_test_check(tz_info.dst_end == s_dst_correct_values[dstid][1]);
  }
}

PBL_TEST(clock, next_monday) {
  struct pbl_tm jan_1 = {
    .tm_sec = 0,  // 0 seconds after the minute
    .tm_min = 0,  // 0 minutes after the hour
    .tm_hour = 0, // 0 hours since midnight
    .tm_mday = 1, // 1st day of the month
    .tm_mon = 0,  // January
    .tm_year = 2014 - 1900,
    .tm_isdst = 0,
  };

  // next Monday (the 6th) at 17:30
  struct pbl_tm jan_6 = {
    .tm_sec = 0,   // 0 seconds after the minute
    .tm_min = 30,  // 30 minutes after the hour
    .tm_hour = 17, // 17 hours since midnight
    .tm_mday = 6,  // 6st day of the month
    .tm_mon = 0,   // January
    .tm_year = 2014 - 1900,
    .tm_isdst = 0,
  };

  // DST info for US/Canada 2014
  TimezoneInfo tz_info = {
    .dst_start = 1394330400, // Sun, 09 Mar 2014 02:00
    .dst_end = 1414893600    // Sun, 02 Nov 2014 02:00
  };
  time_util_update_timezone(&tz_info, 0, 0);
  prv_set_current_time(jan_1);
  pbl_test_assert_eq(clock_to_timestamp(MONDAY, 17, 30), pbl_mktime(&jan_6));
}

PBL_TEST(clock, clock_to_timestamp) {
  s_prefs_24h_style = false;
  fake_rtc_init(0, 0);
  tz_storage_clear();

  static const time_t jan1st_noon_2005 = 1104580800;
  static const int32_t min_gmtoff = -12 * PBL_SEC_PER_HOUR;
  static const int32_t max_gmtoff = 12 * PBL_SEC_PER_HOUR;
  static const int32_t gmtoff_slide = PBL_SEC_PER_MIN;

  TimezoneInfo tzinfo = {};
  tzinfo.dst_id = 0;
  tzinfo.dst_start = tzinfo.dst_end = 0;
  tzinfo.timezone_id = 0;
  for (int32_t gmtoff = min_gmtoff; gmtoff <= max_gmtoff; gmtoff += gmtoff_slide) {
    prv_clock_reset(0);

    tzinfo.tm_gmtoff = gmtoff;
    tz_storage_save(&tzinfo);
    clock_init();
    clock_set_time(jan1st_noon_2005);
    pbl_test_assert_eq(pbl_realtime(), jan1st_noon_2005);

    time_t t = pbl_realtime();
    struct pbl_tm now;
    pbl_localtime_r(&t, &now);
    time_t timestamp = clock_to_timestamp(TODAY, now.tm_hour, now.tm_min + 1);

    pbl_test_assert_eq(timestamp, t + 60);
  }
}

PBL_TEST(clock, cross_dst) {
  struct pbl_tm oct_31 = {
    .tm_sec = 0,
    .tm_min = 59,
    .tm_hour = 23,
    .tm_mday = 31,
    .tm_mon = 9, // Oct
    .tm_year = 2015 - 1900,
    .tm_isdst = 1,
    .tm_gmtoff = -4 * PBL_SEC_PER_HOUR, // EDT (base -5h + 1h DST)
  };

  struct pbl_tm nov_7 = {
    .tm_sec = 0,
    .tm_min = 15,
    .tm_hour = 0,
    .tm_mday = 7,
    .tm_mon = 10, // Nov
    .tm_year = 2015 - 1900,
    .tm_isdst = 0, // Crossing daylight savings time barrier!
    .tm_gmtoff = -5 * PBL_SEC_PER_HOUR,
  };

  // DST info for US/Canada 2015
  TimezoneInfo tz_info = {
    .dst_start = 1425780000, // Sun, 08 Mar 2015 02:00
    .dst_end = 1446343200,   // Sun, 01 Nov 2015 02:00
    .tm_gmtoff = -5 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz_info, 0, 0);
  prv_set_current_time(oct_31);
  pbl_test_assert_eq(clock_to_timestamp(SATURDAY, 0, 15), pbl_mktime(&nov_7));
}

PBL_TEST(clock, today) {
  struct pbl_tm may_30 = {
    .tm_sec = 0,
    .tm_min = 59,
    .tm_hour = 7,
    .tm_mday = 30,
    .tm_mon = 4, // May
    .tm_year = 2016 - 1900,
    .tm_isdst = 1,
    .tm_gmtoff = -4 * PBL_SEC_PER_HOUR, // EDT (base -5h + 1h DST)
  };

  struct pbl_tm may_31 = {
    .tm_sec = 0,
    .tm_min = 0,
    .tm_hour = 5,
    .tm_mday = 31,
    .tm_mon = 4, // May
    .tm_year = 2016 - 1900,
    .tm_isdst = 1,
    .tm_gmtoff = -4 * PBL_SEC_PER_HOUR, // EDT (base -5h + 1h DST)
  };

  // DST info for US/Canada 2016
  TimezoneInfo tz_info = {
    .dst_id = 0,
    .dst_start = 1457834400, // Sun, 13 Mar 2016 02:00
    .dst_end = 1478397600,   // Sun, 06 Nov 2016 02:00
    .tm_gmtoff = -5 * PBL_SEC_PER_HOUR,
  };
  time_util_update_timezone(&tz_info, 0, 0);
  prv_set_current_time(may_30);
  pbl_test_assert_eq(clock_to_timestamp(TODAY, 5, 0), pbl_mktime(&may_31));
}

PBL_TEST(clock, time_until_one_hour_relative) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 10th 2015, 14:00:00
  // Now + two hours
  const int event_time = jun10th_noon_2015 + (2 * PBL_SEC_PER_HOUR);

  // if the event is in 1+ hours, then show the actual time instead of "In X hours"
  const int MAX_RELATIVE_HRS = 1;

  // June 10th 2015, 12:00:00 (T-02:00:00)
  pbl_realtime_set(jun10th_noon_2015);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq(" 2:00 PM", time_buf);

  // June 8th 2015, 14:00:00 (T-48:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Wed,  2:00 PM", time_buf);

  // June 8th 2015, 23:59:58 (T-38:00:02)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (14 * PBL_SEC_PER_HOUR) - 2);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Wed,  2:00 PM", time_buf);

  // June 8th 2015, 23:59:59 (T-38:00:01)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (14 * PBL_SEC_PER_HOUR) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Wed,  2:00 PM", time_buf);

  // June 9th 2015, 14:00:00 (T-24:00:00)
  pbl_realtime_set(event_time - (24 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Wed,  2:00 PM", time_buf);

  // June 9th 2015, 23:59:58 (T-14:00:02)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR) - 2);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Wed,  2:00 PM", time_buf);

  // June 9th 2015, 23:59:59 (T-14:00:01)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Wed,  2:00 PM", time_buf);

  // June 10th 2015, 00:00:00 (T-14:00:00)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq(" 2:00 PM", time_buf);

  // June 10th 2015, 00:00:01 (T-13:59:59)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq(" 2:00 PM", time_buf);

  // June 10th 2015, 12:59:59 (T-01:00:01)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq(" 2:00 PM", time_buf);

  // June 10th 2015, 13:00:00 (T-01:00:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 H", time_buf);

  // June 10th 2015, 13:00:01 (T-00:59:59)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 H", time_buf);

  // June 10th 2015, 13:00:59 (T-00:59:01)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 H", time_buf);

  // June 10th 2015, 13:01:00 (T-00:59:00)
  pbl_realtime_set(event_time - (59 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 59 MIN", time_buf);

  // June 10th 2015, 13:01:59 (T-00:58:01)
  pbl_realtime_set(event_time - (58 * PBL_SEC_PER_MIN) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 59 MIN", time_buf);

  // June 10th 2015, 13:30:00 (T-00:30:00)
  pbl_realtime_set(event_time - (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 30 MIN", time_buf);

  // June 10th 2015, 13:30:29 (T-00:29:31)
  pbl_realtime_set(event_time - (30 * PBL_SEC_PER_MIN) + 29);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 30 MIN", time_buf);

  // June 10th 2015, 13:30:30 (T-00:29:30)
  pbl_realtime_set(event_time - (30 * PBL_SEC_PER_MIN) + 30);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 30 MIN", time_buf);

  // June 10th 2015, 13:30:59 (T-00:29:01)
  pbl_realtime_set(event_time - (30 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 30 MIN", time_buf);

  // June 10th 2015, 13:59:00 (T-00:01:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 MIN", time_buf);

  // June 10th 2015, 13:59:59 (T-00:00:01)
  pbl_realtime_set(event_time - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 MIN", time_buf);

  // June 10th 2015, 14:00:00 (T-00:00:00)
  pbl_realtime_set(event_time);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("NOW", time_buf);
}

PBL_TEST(clock, time_until_twenty_four_hour_relative) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 12th 2015, 12:00
  // Now + two days
  const int event_time = jun10th_noon_2015 + (2 * PBL_SEC_PER_DAY);

  // if the event is in 24 hours on the same day, then show it.
  const int MAX_RELATIVE_HRS = 24;

  // June 10th 2015, 12:00:00 (T-48:00:00)
  pbl_realtime_set(jun10th_noon_2015);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 5th 2015, 12:00:00 (T-7DAY-00:00:00)
  pbl_realtime_set(jun10th_noon_2015 - (7 * PBL_SEC_PER_DAY));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun 12, 12:00 PM", time_buf);

  // June 5th 2015, 12:00:01 (T-7DAY+00:00:01)
  pbl_realtime_set(jun10th_noon_2015 - (7 * PBL_SEC_PER_DAY) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun 12, 12:00 PM", time_buf);

  // June 10th 2015, 23:59:59 (T-2DAY+11:59:59)
  pbl_realtime_set(jun10th_noon_2015 + (12 * PBL_SEC_PER_HOUR) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 11th 2015, 00:00:00 (T-1DAY-12:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 11th 2015, 12:00:00 (T-24:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 11th 2015, 12:00:01 (T-23:59:59)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 11th 2015, 23:59:29 (T-12:00:31)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) - 31);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 11th 2015, 23:59:30 (T-12:00:30)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) - 30);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 11th 2015, 23:59:59 (T-12:00:01)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Fri, 12:00 PM", time_buf);

  // June 12th 2015, 00:00:00 (T-12:00:00)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 12 H", time_buf);

  // June 12th 2015, 00:00:01 (T-11:59:59)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 12 H", time_buf);

  // June 12th 2015, 00:29:29 (T-11:30:31)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) + (29 * PBL_SEC_PER_MIN) + 29);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 12 H", time_buf);

  // June 12th 2015, 00:29:30 (T-11:30:30)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) + (29 * PBL_SEC_PER_MIN) + 30);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 12 H", time_buf);

  // June 12th 2015, 00:29:59 (T-11:30:01)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) + (29 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 12 H", time_buf);

  // June 12th 2015, 00:30:00 (T-11:30:00)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 11 H", time_buf);

  // June 12th 2015, 00:30:01 (T-11:29:59)
  pbl_realtime_set(event_time - (12 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 11 H", time_buf);

  // June 12th 2015, 00:59:59 (T-11:00:01)
  pbl_realtime_set(event_time - (11 * PBL_SEC_PER_HOUR) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 11 H", time_buf);

  // June 12th 2015, 01:00:00 (T-11:00:00)
  pbl_realtime_set(event_time - (11 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 11 H", time_buf);

  // June 12th 2015, 01:00:01 (T-10:59:59)
  pbl_realtime_set(event_time - (11 * PBL_SEC_PER_HOUR) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 11 H", time_buf);

  // June 12th 2015, 01:30:00 (T-10:30:00)
  pbl_realtime_set(event_time - (11 * PBL_SEC_PER_HOUR) + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 10 H", time_buf);
}

PBL_TEST(clock, time_past_two_hour_relative) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 12:00:00
  // Now - one day
  const int event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY;

  // if the event is within 2 hours, then show the actual time instead of "X hours ago"
  const int MAX_RELATIVE_HRS = 2;

  // June 9th 2015, 12:00:00 (T+00:00:00)
  pbl_realtime_set(event_time);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("NOW", time_buf);

  // June 9th 2015, 12:00:59 (T+00:00:59)
  pbl_realtime_set(event_time + (1 * PBL_SEC_PER_MIN) - 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("NOW", time_buf);

  // June 9th 2015, 12:01:00 (T+00:01:00)
  pbl_realtime_set(event_time + (1 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 MIN AGO", time_buf);

  // June 9th 2015, 12:05:00 (T+00:05:00)
  pbl_realtime_set(event_time + (5 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("5 MIN AGO", time_buf);

  // June 9th 2015, 12:10:00 (T+00:10:00)
  pbl_realtime_set(event_time + (10 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("10 MIN AGO", time_buf);

  // June 9th 2015, 12:10:00 (T+00:10:01)
  pbl_realtime_set(event_time + (10 * PBL_SEC_PER_MIN) + 1);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("10 MIN AGO", time_buf);

  // June 9th 2015, 12:10:30 (T+00:10:30)
  pbl_realtime_set(event_time + (10 * PBL_SEC_PER_MIN) + 30);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("10 MIN AGO", time_buf);

  // June 9th 2015, 12:10:59 (T+00:10:59)
  pbl_realtime_set(event_time + (10 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("10 MIN AGO", time_buf);

  // June 9th 2015, 12:59:29 (T+00:59:29)
  pbl_realtime_set(event_time + (59 * PBL_SEC_PER_MIN) + 29);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("59 MIN AGO", time_buf);

  // June 9th 2015, 12:59:30 (T+00:59:30)
  pbl_realtime_set(event_time + (59 * PBL_SEC_PER_MIN) + 30);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("59 MIN AGO", time_buf);

  // June 9th 2015, 12:59:58 (T+00:59:58)
  pbl_realtime_set(event_time + (59 * PBL_SEC_PER_MIN) + 58);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("59 MIN AGO", time_buf);

  // June 9th 2015, 12:59:59 (T+00:59:59)
  pbl_realtime_set(event_time + (59 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("59 MIN AGO", time_buf);

  // June 9th 2015, 13:00:00 (T+01:00:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 H AGO", time_buf);

  // June 9th 2015, 13:29:29 (T+01:29:29)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (29 * PBL_SEC_PER_MIN) + 29);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 H AGO", time_buf);

  // June 9th 2015, 13:29:30 (T+01:29:30)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (29 * PBL_SEC_PER_MIN) + 30);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 H AGO", time_buf);

  // June 9th 2015, 13:30:00 (T+01:30:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 13:59:59 (T+01:59:59)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (59 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 14:00:00 (T+02:00:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("12:00 PM", time_buf);

  // June 9th 2015, 23:59:59 (T+11:59:59)
  pbl_realtime_set(event_time + (11 * PBL_SEC_PER_HOUR) + (59 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("12:00 PM", time_buf);

  // June 10th 2015, 00:00:00 (T+12:00:00)
  pbl_realtime_set(event_time + (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 12:00 PM", time_buf);

  // June 10th 2015, 11:00:00 (T+23:00:00)
  pbl_realtime_set(event_time + (23 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 12:00 PM", time_buf);

  // June 10th 2015, 13:00:00 (T+1DAY+01:00:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_DAY + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 12:00 PM", time_buf);

  // June 11th 2015, 13:00:00 (T+2DAY+01:00:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Tue, 12:00 PM", time_buf);

  // June 16th 2015, 13:00:00 (T+7DAY+01:00:00)
  pbl_realtime_set(event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun  9, 12:00 PM", time_buf);
}

PBL_TEST(clock, time_past_twenty_four_hour_relative) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 12:00:00
  // Now - one day
  const int event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY;

  // if the event is within 24 hours, then show the actual time instead of "X hours ago"
  const int MAX_RELATIVE_HRS = 24;

  // June 9th 2015, 13:30:00 (T+01:30:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 13:59:59 (T+01:59:59)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (59 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 14:00:00 (T+02:00:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 23:59:59 (T+11:59:59)
  pbl_realtime_set(event_time + (11 * PBL_SEC_PER_HOUR) + (59 * PBL_SEC_PER_MIN) + 59);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("12 H AGO", time_buf);

  // June 10th 2015, 00:00:00 (T+12:00:00)
  pbl_realtime_set(event_time + (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 12:00 PM", time_buf);

  // June 10th 2015, 11:00:00 (T+23:00:00)
  pbl_realtime_set(event_time + (23 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 12:00 PM", time_buf);
}

PBL_TEST(clock, time_12h_style) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 16:00:00
  // Now - one day
  const int event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);

  // if the event is within 24 hours, then show the actual time instead of "X hours ago"
  const int MAX_RELATIVE_HRS = 13;

  clock_set_24h_style(false);
  // June 9th 2015, 17:00:00 (T+01:00:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 H AGO", time_buf);

  // June 9th 2015, 17:30:00 (T+01:30:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 16:01:00 (T+00:01:00)
  pbl_realtime_set(event_time + (1 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 MIN AGO", time_buf);

  // June 9th 2015, 16:02:00 (T+00:02:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 MIN AGO", time_buf);

  // June 9th 2015, 15:00:00 (T-01:00:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 H", time_buf);

  // June 9th 2015, 14:00:00 (T-02:00:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 2 H", time_buf);

  // June 9th 2015, 15:59:00 (T-00:01:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 MIN", time_buf);

  // June 9th 2015, 15:58:00 (T-00:02:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 2 MIN", time_buf);

  // June 10th 2015, 04:00:00 (T+12:00:00)
  pbl_realtime_set(event_time + (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday,  4:00 PM", time_buf);

  // June 9th 2015, 02:00:00 (T-14:00:00)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq(" 4:00 PM", time_buf);

  // June 8th 2015, 16:00:00 (T-48:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Tue,  4:00 PM", time_buf);

  // June 16th 2015, 17:00:00 (T+7DAY+01:00:00)
  pbl_realtime_set(event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun  9,  4:00 PM", time_buf);
}

PBL_TEST(clock, time_24h_style) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 16:00:00
  // Now - one day
  const int event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);

  // if the event is within 24 hours, then show the actual time instead of "X hours ago"
  const int MAX_RELATIVE_HRS = 13;

  clock_set_24h_style(true);
  // June 9th 2015, 17:00:00 (T+01:00:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR);
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 H AGO", time_buf);

  // June 9th 2015, 17:30:00 (T+01:30:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 H AGO", time_buf);

  // June 9th 2015, 16:01:00 (T+00:01:00)
  pbl_realtime_set(event_time + (1 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 MIN AGO", time_buf);

  // June 9th 2015, 16:02:00 (T+00:02:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 MIN AGO", time_buf);

  // June 9th 2015, 15:00:00 (T-01:00:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 H", time_buf);

  // June 9th 2015, 14:00:00 (T-02:00:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 2 H", time_buf);

  // June 9th 2015, 15:59:00 (T-00:01:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 1 MIN", time_buf);

  // June 9th 2015, 15:58:00 (T-00:02:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_MIN));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("IN 2 MIN", time_buf);

  // June 10th 2015, 04:00:00 (T+12:00:00)
  pbl_realtime_set(event_time + (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 16:00", time_buf);

  // June 9th 2015, 02:00:00 (T-14:00:00)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("16:00", time_buf);

  // June 8th 2015, 16:00:00 (T-48:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Tue, 16:00", time_buf);

  // June 16th 2015, 17:00:00 (T+7DAY+01:00:00)
  pbl_realtime_set(event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time_capitalized(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun  9, 16:00", time_buf);
}

PBL_TEST(clock, time_12h_lower_style) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 16:00:00
  // Now - one day
  const int event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);

  // if the event is within 24 hours, then show the actual time instead of "X hours ago"
  const int MAX_RELATIVE_HRS = 13;

  clock_set_24h_style(false);
  // June 9th 2015, 17:00:00 (T+01:00:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR);
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("An hour ago", time_buf);

  // June 9th 2015, 17:30:00 (T+01:30:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 hours ago", time_buf);

  // June 9th 2015, 16:01:00 (T+00:01:00)
  pbl_realtime_set(event_time + (1 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 minute ago", time_buf);

  // June 9th 2015, 16:02:00 (T+00:02:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 minutes ago", time_buf);

  // June 9th 2015, 15:00:00 (T-01:00:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 1 hour", time_buf);

  // June 9th 2015, 14:00:00 (T-02:00:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 2 hours", time_buf);

  // June 9th 2015, 15:59:00 (T-00:01:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 1 minute", time_buf);

  // June 9th 2015, 15:58:00 (T-00:02:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 2 minutes", time_buf);

  // June 10th 2015, 04:00:00 (T+12:00:00)
  pbl_realtime_set(event_time + (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday,  4:00 PM", time_buf);

  // June 9th 2015, 02:00:00 (T-14:00:00)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq(" 4:00 PM", time_buf);

  // June 8th 2015, 16:00:00 (T-48:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Tue,  4:00 PM", time_buf);

  // June 16th 2015, 17:00:00 (T+7DAY+01:00:00)
  pbl_realtime_set(event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun  9,  4:00 PM", time_buf);
}

PBL_TEST(clock, time_24h_lower_style) {
  char time_buf[64];

  const int jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 16:00:00
  // Now - one day
  const int event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);

  // if the event is within 24 hours, then show the actual time instead of "X hours ago"
  const int MAX_RELATIVE_HRS = 13;

  clock_set_24h_style(true);
  // June 9th 2015, 17:00:00 (T+01:00:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR);
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("An hour ago", time_buf);

  // June 9th 2015, 17:30:00 (T+01:30:00)
  pbl_realtime_set(event_time + PBL_SEC_PER_HOUR + (30 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 hours ago", time_buf);

  // June 9th 2015, 16:01:00 (T+00:01:00)
  pbl_realtime_set(event_time + (1 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("1 minute ago", time_buf);

  // June 9th 2015, 16:02:00 (T+00:02:00)
  pbl_realtime_set(event_time + (2 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("2 minutes ago", time_buf);

  // June 9th 2015, 15:00:00 (T-01:00:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 1 hour", time_buf);

  // June 9th 2015, 14:00:00 (T-02:00:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 2 hours", time_buf);

  // June 9th 2015, 15:59:00 (T-00:01:00)
  pbl_realtime_set(event_time - (1 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 1 minute", time_buf);

  // June 9th 2015, 15:58:00 (T-00:02:00)
  pbl_realtime_set(event_time - (2 * PBL_SEC_PER_MIN));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("In 2 minutes", time_buf);

  // June 10th 2015, 04:00:00 (T+12:00:00)
  pbl_realtime_set(event_time + (12 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Yesterday, 16:00", time_buf);

  // June 9th 2015, 02:00:00 (T-14:00:00)
  pbl_realtime_set(event_time - (14 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("16:00", time_buf);

  // June 8th 2015, 16:00:00 (T-48:00:00)
  pbl_realtime_set(event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Tue, 16:00", time_buf);

  // June 16th 2015, 17:00:00 (T+7DAY+01:00:00)
  pbl_realtime_set(event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR));
  clock_get_until_time(time_buf, sizeof(time_buf), event_time, MAX_RELATIVE_HRS);
  pbl_test_assert_str_eq("Jun  9, 16:00", time_buf);
}

PBL_TEST(clock, month_named_date) {
  char time_buf[64];

  const time_t jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 16:00:00
  // Now - one day
  const time_t event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);
  time_t format_time;

  clock_set_24h_style(true);
  // June 9th 2015, 12:00:00 (-07:00:00)
  format_time = event_time + PBL_SEC_PER_HOUR;
  clock_get_month_named_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("June 9", time_buf);

  // June 10th 2015, 12:00:00 (-07:00:00)
  format_time = event_time + (24 * PBL_SEC_PER_HOUR);
  clock_get_month_named_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("June 10", time_buf);

  // June 7th 2015, 12:00:00 (-07:00:00)
  format_time = event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR);
  clock_get_month_named_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("June 7", time_buf);

  // June 16th 2015, 13:00:00 (-07:00:00)
  format_time = event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR);
  clock_get_month_named_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("June 16", time_buf);
}

PBL_TEST(clock, month_named_abbrev_date) {
  char time_buf[64];

  const time_t jun10th_noon_2015 = 1433937600;

  prv_clock_reset(0);
  pbl_realtime_set(jun10th_noon_2015);

  // Our test event is at June 9th 2015, 16:00:00
  // Now - one day
  const time_t event_time = jun10th_noon_2015 - PBL_SEC_PER_DAY + (4 * PBL_SEC_PER_HOUR);
  time_t format_time;

  clock_set_24h_style(true);
  // June 9th 2015, 12:00:00 (-07:00:00)
  format_time = event_time + PBL_SEC_PER_HOUR;
  clock_get_month_named_abbrev_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("Jun 9", time_buf);

  // June 10th 2015, 12:00:00 (-07:00:00)
  format_time = event_time + (24 * PBL_SEC_PER_HOUR);
  clock_get_month_named_abbrev_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("Jun 10", time_buf);

  // June 7th 2015, 12:00:00 (-07:00:00)
  format_time = event_time - PBL_SEC_PER_DAY - (24 * PBL_SEC_PER_HOUR);
  clock_get_month_named_abbrev_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("Jun 7", time_buf);

  // June 16th 2015, 13:00:00 (-07:00:00)
  format_time = event_time + (7 * PBL_SEC_PER_DAY) + (1 * PBL_SEC_PER_HOUR);
  clock_get_month_named_abbrev_date(time_buf, sizeof(time_buf), format_time);
  pbl_test_assert_str_eq("Jun 16", time_buf);
}

static int prv_read_catalog(void *data, uint32_t offset, void *buf, size_t length) {
  if (fseek(data, offset, SEEK_SET) != 0 || fread(buf, 1, length, data) != length) {
    return -EIO;
  }
  return 0;
}

PBL_TEST(clock, month_named_date_translated_order) {
  char time_buf[64];

  // Has "%e %B" for "%B %e"
  FILE *file = fopen(OS_FIXTURE_PATH "i18n/fr_FR.mo", "rb");
  pbl_test_assert(file != nullptr);
  pbl_test_assert_eq(fseek(file, 0, SEEK_END), 0);
  const struct pbl_i18n_catalog catalog = {
    .read = prv_read_catalog,
    .data = file,
    .size = ftell(file),
  };
  pbl_test_assert_eq(pbl_i18n_set_catalog(&catalog), 0);

  prv_clock_reset(0);
  // June 9th 2015, 16:00:00
  size_t len = clock_get_month_named_date(time_buf, sizeof(time_buf), 1433865600);
  pbl_test_assert_str_eq("9 June", time_buf);
  pbl_test_assert_eq(len, strlen(time_buf));

  len = clock_get_month_named_date(time_buf, sizeof(time_buf), 1433865600 + PBL_SEC_PER_DAY);
  pbl_test_assert_str_eq("10 June", time_buf);
  pbl_test_assert_eq(len, strlen(time_buf));

  pbl_test_assert_eq(pbl_i18n_set_catalog(nullptr), 0);
  fclose(file);
}

PBL_TEST(clock, relative_daypart_string) {
  const char *daypart_string = nullptr;

  const char morning[] = "this morning";                  // anything before 12pm of the current day
  const char afternoon[] = "this afternoon";              // 12pm today
  const char evening[] = "this evening";                  // 6pm today
  const char tonight[] = "tonight";                       // 9pm today
  const char tomorrow_morning[] = "tomorrow morning";     // 9am tomorrow
  const char tomorrow_afternoon[] = "tomorrow afternoon"; // 12pm tomorrow
  const char tomorrow_evening[] = "tomorrow evening";     // 6pm tomorrow
  const char tomorrow_night[] = "tomorrow night";         // 9pm tomorrow
  // starting 9am 2 days from now and ends midnight 2 days from now
  const char day_after_tomorrow[] = "the day after tomorrow";
  const char future[] = "the foreseeable future"; // Catchall for beyond 3 days

  // Our test event is at Feb 24 2015, 4:59:00 AM (Day of Second kickstarter)
  const int feb24_2015 = 1424753940;

  prv_clock_reset(0);
  pbl_realtime_set(feb24_2015);

  time_t timestamp = pbl_realtime();

  // The following are for "Powered 'til"
  // Which is read as "Powered 'til at least" ...

  // (4am today) Any time before 12pm is this morning
  daypart_string = clock_get_relative_daypart_string(timestamp, 0 /* hours_in_the_future */);
  pbl_test_assert_str_eq(morning, daypart_string);

  // (8am today) time before 12pm is this morning
  daypart_string = clock_get_relative_daypart_string(timestamp, 4 /* hours_in_the_future */);
  pbl_test_assert_str_eq(morning, daypart_string);

  // (9am today) time before 12pm is this morning
  daypart_string = clock_get_relative_daypart_string(timestamp, 5 /* hours_in_the_future */);
  pbl_test_assert_str_eq(morning, daypart_string);

  // (4pm today) time between 12pm and 6pm is this afternoon
  daypart_string = clock_get_relative_daypart_string(timestamp, 12 /* hours_in_the_future */);
  pbl_test_assert_str_eq(afternoon, daypart_string);

  // (8pm today) time between 6pm and 9pm is this evening
  daypart_string = clock_get_relative_daypart_string(timestamp, 16 /* hours_in_the_future */);
  pbl_test_assert_str_eq(evening, daypart_string);

  // (9pm today) time between 9pm and tomorrow 9am is tonight
  daypart_string = clock_get_relative_daypart_string(timestamp, 17 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tonight, daypart_string);

  // (8am tomorrow) time between 9pm and tomorrow 9am is tonight
  daypart_string = clock_get_relative_daypart_string(timestamp, 28 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tonight, daypart_string);

  // (9am tomorrow) time tomorrow between 9am and 12pm is tomorrow morning
  daypart_string = clock_get_relative_daypart_string(timestamp, 29 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tomorrow_morning, daypart_string);

  // (12pm tomorrow) time tomorrow between 12pm and 6pm is tomorrow afternoon
  daypart_string = clock_get_relative_daypart_string(timestamp, 32 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tomorrow_afternoon, daypart_string);

  // (6pm tomorrow) time tomorrow between 6pm and 9pm is tomorrow evening
  daypart_string = clock_get_relative_daypart_string(timestamp, 38 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tomorrow_evening, daypart_string);

  // (9pm tomorrow) time tomorrow between 9pm and 9am the next day is tomorrow night
  daypart_string = clock_get_relative_daypart_string(timestamp, 41 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tomorrow_night, daypart_string);

  // (9am 2 days from now) time between 9am and 9pm 2 days from now
  daypart_string = clock_get_relative_daypart_string(timestamp, 53 /* hours_in_the_future */);
  pbl_test_assert_str_eq(day_after_tomorrow, daypart_string);

  // (11pm 2 days from now) time between 2 days from now 9am and midnight is the day after tomorrow
  daypart_string = clock_get_relative_daypart_string(timestamp, 67 /* hours_in_the_future */);
  pbl_test_assert_str_eq(day_after_tomorrow, daypart_string);

  // (midnight 2 days from now) time between 2 days from now 9am and midnight
  // is the day after tomorrow
  daypart_string = clock_get_relative_daypart_string(timestamp, 68 /* hours_in_the_future */);
  pbl_test_assert_str_eq(day_after_tomorrow, daypart_string);

  // (1am 3 days from now) Anything after 2 days from now becomes "the foreseeable future"
  daypart_string = clock_get_relative_daypart_string(timestamp, 69 /* hours_in_the_future */);
  pbl_test_assert_str_eq(future, daypart_string);

  // Our test event is at Oct 31 2015, 22:00:00
  const int oct31_2015 = 1446328800;

  prv_clock_reset(0);
  pbl_realtime_set(oct31_2015);

  timestamp = pbl_realtime();

  // (10pm today) time between 9pm and tomorrow 9am is tonight
  daypart_string = clock_get_relative_daypart_string(timestamp, 0 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tonight, daypart_string);

  // (9am tomorrow) time between 9pm and tomorrow 9am is tomorrow morning
  daypart_string = clock_get_relative_daypart_string(timestamp, 11 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tomorrow_morning, daypart_string);

  // Our test event is at Jan 1st 2016, 21:00:00
  const int jan1_2016 = 1451682000;

  prv_clock_reset(0);
  pbl_realtime_set(jan1_2016);

  timestamp = pbl_realtime();

  // (9pm today) time between 9pm and tomorrow 9am is tonight
  daypart_string = clock_get_relative_daypart_string(timestamp, 0 /* hours_in_the_future */);
  pbl_test_assert_str_eq(tonight, daypart_string);
}

PBL_TEST(clock, hour_and_minute_add) {
  int hour = 10;
  int minute = 15;
  clock_hour_and_minute_add(&hour, &minute, -30);
  pbl_test_assert_eq(hour, 9);
  pbl_test_assert_eq(minute, 45);

  hour = 23;
  minute = 15;
  clock_hour_and_minute_add(&hour, &minute, 65);
  pbl_test_assert_eq(hour, 0);
  pbl_test_assert_eq(minute, 20);

  hour = 0;
  minute = 15;
  clock_hour_and_minute_add(&hour, &minute, -30);
  pbl_test_assert_eq(hour, 23);
  pbl_test_assert_eq(minute, 45);
}

// Once a DST period ends the stored period becomes next year's. Times within the period that
// just ended must still read as DST, also after a reboot.
static void prv_check_prev_dst_kept(uint8_t dst_id, time_t in_prev) {
  fake_rtc_init(0, in_prev);
  tz_storage_clear();
  clock_init();

  TimezoneInfo prev = {
    .tm_zone = "TST",
    .dst_id = dst_id,
    .tm_gmtoff = s_dst_correct_values[dst_id][2],
  };
  prv_update_dstrule_timestamps_by_dstzone_id(&prev, in_prev);
  pbl_test_assert(prev.dst_start <= in_prev && in_prev < prev.dst_end);

  time_t now = prev.dst_end + PBL_SEC_PER_HOUR;
  TimezoneInfo tz_info = prev;
  prv_update_dstrule_timestamps_by_dstzone_id(&tz_info, now);
  pbl_test_assert(tz_info.dst_start > prev.dst_end);
  prv_update_time_info_and_generate_event(&now, &tz_info);

  pbl_test_assert(pbl_tz_is_dst(prev.dst_start));
  pbl_test_assert(pbl_tz_is_dst(prev.dst_end - 1));
  pbl_test_assert(!pbl_tz_is_dst(prev.dst_start - 1));
  pbl_test_assert(!pbl_tz_is_dst(prev.dst_end));
  pbl_test_assert(!pbl_tz_is_dst(now));

  // Reboot: the stored timezone only holds the next period until the previous one is loaded
  clock_init();
  pbl_test_assert(!pbl_tz_is_dst(prev.dst_end - 1));
  clock_init_prev_dst();
  pbl_test_assert(pbl_tz_is_dst(prev.dst_start));
  pbl_test_assert(pbl_tz_is_dst(prev.dst_end - 1));
  pbl_test_assert(!pbl_tz_is_dst(prev.dst_end));
  pbl_test_assert(!pbl_tz_is_dst(now));

  tz_storage_clear();
  time_util_update_timezone(&(TimezoneInfo){}, 0, 0);
}

PBL_TEST(clock, prev_dst_kept_northern) {
  // Canada, 2026-11-01 04:00 UTC: local midnight while still on EDT
  prv_check_prev_dst_kept(8, 1793505600);
}

PBL_TEST(clock, prev_dst_kept_southern) {
  // Chatham, DST spans the new year: 2026-01-15 00:00 UTC
  prv_check_prev_dst_kept(9, 1768435200);
}

// Time endpoint
///////////////////////////

static size_t prv_timezone_msg(uint8_t *msg, time_t utc, int16_t offset_min, const char *name) {
  const size_t name_len = strlen(name);
  msg[0] = 0x03;
  msg[1] = (uint8_t)(utc >> 24);
  msg[2] = (uint8_t)(utc >> 16);
  msg[3] = (uint8_t)(utc >> 8);
  msg[4] = (uint8_t)utc;
  msg[5] = (uint8_t)((uint16_t)offset_min >> 8);
  msg[6] = (uint8_t)offset_min;
  msg[7] = (uint8_t)name_len;
  memcpy(&msg[8], name, name_len);
  return 8 + name_len;
}

static void prv_clear_timezone(void) {
  tz_storage_clear();
  time_util_update_timezone(&(TimezoneInfo){}, 0, 0);
}

// A fixed offset with no region, as the phone sets for an unknown one
static void prv_set_offset_timezone(int32_t gmtoff) {
  TimezoneInfo tz_info = {.tm_zone = "TST", .timezone_id = -1, .tm_gmtoff = gmtoff};
  tz_storage_save(&tz_info);
  clock_init();
  clock_set_24h_style(false);
}

PBL_TEST(clock, endpoint_get_time) {
  fake_rtc_init(0, 0x12345678);
  const uint8_t msg[] = {0x00};
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(s_send_count, 1);
  pbl_test_assert_eq(s_sent_endpoint, 11);
  const uint8_t expected[] = {0x01, 0x12, 0x34, 0x56, 0x78};
  pbl_test_assert_eq(s_sent_len, sizeof(expected));
  pbl_test_assert_mem_eq(s_sent, expected, sizeof(expected));
}

PBL_TEST(clock, endpoint_ignores_other_commands) {
  fake_rtc_init(0, 1000);
  prv_reset_time_changes();
  const uint8_t request[] = {0x04};
  pbl_pp_endpoint_0x000b.handler(NULL, request, sizeof(request));
  const uint8_t unknown[] = {0x7f, 0x00};
  pbl_pp_endpoint_0x000b.handler(NULL, unknown, sizeof(unknown));
  pbl_test_assert_eq(s_send_count, 0);
  pbl_test_assert_eq(s_num_time_changes, 0);
  pbl_test_assert_eq(pbl_realtime(), 1000);
}

PBL_TEST(clock, endpoint_set_local_time) {
  // the deprecated command sends local time
  fake_rtc_init(0, 0);
  prv_set_offset_timezone(2 * PBL_SEC_PER_HOUR);
  prv_reset_time_changes();
  uint8_t msg[] = {0x02, 0x54, 0xA5, 0x3B, 0xC0}; // 1420114880
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(pbl_realtime(), 1420114880 - 2 * PBL_SEC_PER_HOUR);
  pbl_test_assert_eq(s_num_time_changes, 1);

  // without a timezone it is taken as is
  prv_clear_timezone();
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(pbl_realtime(), 1420114880);

  // manual time: ignored
  s_time_source_manual = true;
  fake_rtc_init(0, 5);
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(pbl_realtime(), 5);
}

PBL_TEST(clock, time_change_reaches_services) {
  fake_rtc_init(0, 1000);
  prv_clear_timezone();
  prv_reset_time_changes();

  // A small correction
  uint8_t msg[] = {0x02, 0x00, 0x00, 0x03, 0xf7}; // 1015
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(s_num_time_changes, 1);
  pbl_test_assert_eq(s_num_cron_corrections, 1);
  pbl_test_assert_eq(s_num_alarm_clock_changes, 0);
  pbl_test_assert_eq(s_num_wakeup_changes, 1);
  pbl_test_assert_eq(s_num_dnd_clock_changes, 1);
  pbl_test_assert_eq(s_num_light_clock_changes, 1);
  pbl_test_assert_eq(s_num_services_time_changes, 1);

  // More than 15 s
  msg[3] = 0x04;
  msg[4] = 0x07; // 1031
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(s_num_alarm_clock_changes, 1);
  pbl_test_assert_eq(s_num_wakeup_significant_changes, 1);
  pbl_test_assert_eq(s_num_cron_changes, 1);
  pbl_test_assert_eq(s_cron_utc_time_delta, 16);
  pbl_test_assert_eq(s_cron_gmt_offset_delta, 0);
  pbl_test_assert(!s_cron_dst_changed);
  pbl_test_assert_eq(s_num_cron_corrections, 1);
  pbl_test_assert_eq(s_num_wakeup_changes, 2);

  // In launcher panic, only the services follow
  s_launcher_panic_error = 1;
  msg[4] = 0x17; // 1047
  pbl_pp_endpoint_0x000b.handler(NULL, msg, sizeof(msg));
  pbl_test_assert_eq(s_num_time_changes, 3);
  pbl_test_assert_eq(s_num_services_time_changes, 3);
  pbl_test_assert_eq(s_num_alarm_clock_changes, 1);
  pbl_test_assert_eq(s_num_wakeup_changes, 2);
  s_launcher_panic_error = 0;
}

PBL_TEST(clock, endpoint_set_time_and_region) {
  fake_rtc_init(0, 0);
  prv_clear_timezone();
  clock_init();
  prv_reset_time_changes();

  // 2015-01-01 12:00 UTC, Los Angeles
  uint8_t msg[64];
  const char *name = "America/Los_Angeles";
  const size_t len = prv_timezone_msg(msg, 1420113600, -480, name);
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len);

  pbl_test_assert_eq(pbl_realtime(), 1420113600);
  pbl_test_assert(clock_is_timezone_set());
  const int region = timezone_database_find_region_by_name(name, strlen(name));
  pbl_test_assert(region >= 0);
  pbl_test_assert_eq(clock_get_timezone_region_id(), region);
  pbl_test_assert_eq(s_automatic_timezone_id, region);
  pbl_test_assert_eq(pbl_tz_gmtoff(), -8 * PBL_SEC_PER_HOUR);
  pbl_test_assert_eq(s_num_time_changes, 1);
  pbl_test_assert_eq(s_cron_gmt_offset_delta, -8 * PBL_SEC_PER_HOUR);

  char region_name[TIMEZONE_NAME_LENGTH];
  clock_get_timezone_region(region_name, sizeof(region_name));
  pbl_test_assert_str_eq(region_name, name);
  clock_get_timezone_region(NULL, 0);

  // in July the region is on daylight time
  const size_t july_len = prv_timezone_msg(msg, 1435752000, -420, name);
  pbl_pp_endpoint_0x000b.handler(NULL, msg, july_len);
  pbl_test_assert(pbl_tz_is_dst(pbl_realtime()));

  prv_clear_timezone();
}

PBL_TEST(clock, endpoint_unknown_region) {
  fake_rtc_init(0, 0);
  prv_clear_timezone();
  clock_init();

  uint8_t msg[64];
  size_t len = prv_timezone_msg(msg, 1420113600, 330, "Nowhere/Land");
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len);
  pbl_test_assert_eq(pbl_tz_gmtoff(), 330 * PBL_SEC_PER_MIN);
  pbl_test_assert_eq(clock_get_timezone_region_id(), -1);
  pbl_test_assert_eq(s_automatic_timezone_id, -1);
  char region_name[TIMEZONE_NAME_LENGTH];
  clock_get_timezone_region(region_name, sizeof(region_name));
  pbl_test_assert_str_eq(region_name, "UTC+5.50");

  // no name at all
  len = prv_timezone_msg(msg, 1420113600, -240, "");
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len);
  clock_get_timezone_region(region_name, sizeof(region_name));
  pbl_test_assert_str_eq(region_name, "UTC-4");

  // a wrong length is dropped
  len = prv_timezone_msg(msg, 1, 60, "X");
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len + 1);
  pbl_test_assert_eq(pbl_realtime(), 1420113600);
  pbl_test_assert_eq(pbl_tz_gmtoff(), -4 * PBL_SEC_PER_HOUR);

  prv_clear_timezone();
  clock_get_timezone_region(region_name, sizeof(region_name));
  pbl_test_assert_str_eq(region_name, "---");
}

PBL_TEST(clock, endpoint_manual_sources) {
  fake_rtc_init(0, 100);
  prv_set_offset_timezone(PBL_SEC_PER_HOUR);
  uint8_t msg[64];
  const size_t len = prv_timezone_msg(msg, 1420113600, -480, "America/Los_Angeles");

  // manual timezone: only the time is taken, and the phone's region still recorded
  clock_set_manual_timezone_source(true);
  pbl_test_assert(clock_timezone_source_is_manual());
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len);
  pbl_test_assert_eq(pbl_realtime(), 1420113600);
  pbl_test_assert_eq(pbl_tz_gmtoff(), PBL_SEC_PER_HOUR);
  pbl_test_assert(s_automatic_timezone_id >= 0);
  clock_set_manual_timezone_source(false);

  // manual time: nothing is taken
  clock_set_manual_time_source(true);
  pbl_test_assert(clock_time_source_is_manual());
  fake_rtc_init(0, 100);
  prv_timezone_msg(msg, 1420113600, -480, "America/Los_Angeles");
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len);
  pbl_test_assert_eq(pbl_realtime(), 100);
  pbl_test_assert_eq(pbl_tz_gmtoff(), PBL_SEC_PER_HOUR);
  clock_set_manual_time_source(false);
  pbl_test_assert(!clock_time_source_is_manual());

  prv_clear_timezone();
}

PBL_TEST(clock, request_time_from_phone) {
  clock_request_time_from_phone();
  pbl_test_assert_eq(s_send_count, 1);
  pbl_test_assert_eq(s_sent_endpoint, 11);
  pbl_test_assert_eq(s_sent_len, 1);
  pbl_test_assert_eq(s_sent[0], 0x04);

  s_system_session = NULL;
  clock_request_time_from_phone();
  pbl_test_assert_eq(s_send_count, 1);
}

PBL_TEST(clock, set_timezone_by_region_and_time) {
  fake_rtc_init(0, 1420113600);
  prv_set_offset_timezone(0);
  const char *name = "Europe/Madrid";
  const int region = timezone_database_find_region_by_name(name, strlen(name));
  pbl_test_assert(region >= 0);
  clock_set_timezone_by_region_id(region);
  pbl_test_assert_eq(clock_get_timezone_region_id(), region);
  pbl_test_assert_eq(pbl_tz_gmtoff(), PBL_SEC_PER_HOUR);

  // setting the time keeps the region and updates its DST period
  clock_set_time(1435752000);
  pbl_test_assert_eq(pbl_realtime(), 1435752000);
  pbl_test_assert(pbl_tz_is_dst(pbl_realtime()));

  clock_timezone_clear();
  pbl_test_assert(!clock_is_timezone_set());
  time_util_update_timezone(&(TimezoneInfo){}, 0, 0);
}

PBL_TEST(clock, dst_change_raises_an_event) {
  const char *name = "Europe/Madrid";
  const int region = timezone_database_find_region_by_name(name, strlen(name));
  // 2015-03-29 00:59 UTC, a minute before DST starts
  fake_rtc_init(0, 1427590740);
  prv_set_offset_timezone(0);
  clock_set_timezone_by_region_id(region);
  clock_init();
  prv_reset_time_changes();

  prv_watch_dst(NULL);
  pbl_test_assert_eq(s_num_time_changes, 0);

  fake_rtc_increment_time(60);
  prv_watch_dst(NULL);
  pbl_test_assert_eq(s_num_time_changes, 1);
  pbl_test_assert(s_cron_dst_changed);

  // only once
  prv_watch_dst(NULL);
  pbl_test_assert_eq(s_num_time_changes, 1);
  prv_clear_timezone();
}

// Formatting
///////////////////////////

PBL_TEST(clock, format_time) {
  char buf[16];
  clock_set_24h_style(true);
  pbl_test_assert(clock_is_24h_style());
  clock_format_time(buf, sizeof(buf), 7, 5, true);
  pbl_test_assert_str_eq(buf, "7:05");
  clock_format_time(buf, sizeof(buf), 19, 30, true);
  pbl_test_assert_str_eq(buf, "19:30");

  clock_set_24h_style(false);
  clock_format_time(buf, sizeof(buf), 7, 5, true);
  pbl_test_assert_str_eq(buf, "7:05 AM");
  clock_format_time(buf, sizeof(buf), 0, 5, false);
  pbl_test_assert_str_eq(buf, "12:05AM");
  clock_format_time(buf, sizeof(buf), 19, 30, true);
  pbl_test_assert_str_eq(buf, "7:30 PM");
  clock_format_time(buf, sizeof(buf), 12, 0, false);
  pbl_test_assert_str_eq(buf, "12:00PM");

  pbl_test_assert_eq(clock_format_time(buf, 0, 1, 2, true), 0);
  pbl_test_assert_eq(clock_format_time(NULL, 4, 1, 2, true), 0);
}

PBL_TEST(clock, copy_time_strings) {
  fake_rtc_init(0, 0);
  prv_set_offset_timezone(0);
  // 2015-01-01 15:04 UTC
  fake_rtc_init(0, 1420124640);
  char buf[16];
  clock_copy_time_string(buf, sizeof(buf));
  pbl_test_assert_str_eq(buf, "3:04 PM");
  clock_copy_time_string_timestamp(buf, sizeof(buf), 1420124640 - 6 * PBL_SEC_PER_HOUR);
  pbl_test_assert_str_eq(buf, "9:04 AM");

  char number[8];
  char word[8];
  clock_get_time_number(number, sizeof(number), 1420124640);
  clock_get_time_word(word, sizeof(word), 1420124640);
  pbl_test_assert_str_eq(number, "3:04");
  pbl_test_assert_str_eq(word, "PM");

  clock_set_24h_style(true);
  clock_get_time_number(number, sizeof(number), 1420124640);
  pbl_test_assert_eq(clock_get_time_word(word, sizeof(word), 1420124640), 0);
  pbl_test_assert_str_eq(number, "15:04");
  pbl_test_assert_str_eq(word, "");

  struct pbl_tm tm;
  clock_get_time_tm(&tm);
  pbl_test_assert_eq(tm.tm_hour, 15);
  pbl_test_assert_eq(tm.tm_min, 4);

  char long_buf[TIME_STRING_BUFFER_SIZE];
  pbl_test_assert_ptr_eq(time_t_to_string(long_buf, 1420124640), long_buf);
  pbl_test_assert(strlen(long_buf) > 0);
}

PBL_TEST(clock, friendly_date) {
  fake_rtc_init(0, 0);
  prv_set_offset_timezone(0);
  // Thursday 2015-01-01 12:00 UTC
  const time_t now = 1420113600;
  fake_rtc_init(0, now);
  char buf[32];
  clock_get_friendly_date(buf, sizeof(buf), now + PBL_SEC_PER_HOUR);
  pbl_test_assert_str_eq(buf, "Today");
  clock_get_friendly_date(buf, sizeof(buf), now - PBL_SEC_PER_DAY);
  pbl_test_assert_str_eq(buf, "Yesterday");
  clock_get_friendly_date(buf, sizeof(buf), now + PBL_SEC_PER_DAY);
  pbl_test_assert_str_eq(buf, "Tomorrow");
  clock_get_friendly_date(buf, sizeof(buf), now + 3 * PBL_SEC_PER_DAY);
  pbl_test_assert_str_eq(buf, "Sunday");
  clock_get_friendly_date(buf, sizeof(buf), now + 20 * PBL_SEC_PER_DAY);
  pbl_test_assert_str_eq(buf, "January 21");
}

PBL_TEST(clock, dates_and_relative_wrappers) {
  fake_rtc_init(0, 0);
  prv_set_offset_timezone(0);
  const time_t now = 1420113600;
  fake_rtc_init(0, now);
  char buf[64];

  clock_get_date(buf, sizeof(buf), now);
  pbl_test_assert(strlen(buf) > 0);
  struct pbl_tm tm;
  pbl_localtime_r(&now, &tm);
  char tm_buf[64];
  clock_get_date_tm(tm_buf, sizeof(tm_buf), &tm);
  pbl_test_assert_str_eq(buf, tm_buf);
  clock_get_day_date(buf, sizeof(buf), now);
  pbl_test_assert(strlen(buf) > 0);

  clock_get_since_time(buf, sizeof(buf), now - 5 * PBL_SEC_PER_MIN);
  pbl_test_assert_str_eq(buf, "5 minutes ago");
  clock_get_until_time(buf, sizeof(buf), now + 5 * PBL_SEC_PER_MIN, 24);
  pbl_test_assert_str_eq(buf, "In 5 minutes");
  clock_get_until_time_without_fulltime(buf, sizeof(buf), now + 3 * PBL_SEC_PER_HOUR, 1);
  pbl_test_assert(strlen(buf) > 0);
}

PBL_TEST(clock, event_relative_time) {
  fake_rtc_init(0, 0);
  prv_set_offset_timezone(0);
  const time_t now = 1420113600; // 12:00
  const time_t today = 1420070400;
  fake_rtc_init(0, now);
  char number[16];
  char word[16];

  // all day
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word), today, 0, today,
                                       true);
  pbl_test_assert_str_eq(word, "Today");
  pbl_test_assert_str_eq(number, "");
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word), today, 0,
                                       today + PBL_SEC_PER_DAY, true);
  pbl_test_assert_str_eq(word, "All day");

  // in 30 minutes
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word),
                                       now + 30 * PBL_SEC_PER_MIN, 30, today, false);
  pbl_test_assert_str_eq(number, "30");
  pbl_test_assert_str_eq(word, " MIN. TO");

  // in under a minute
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word), now + 10, 30,
                                       today, false);
  pbl_test_assert_str_eq(word, "Now");
  pbl_test_assert_str_eq(number, "");

  // in three hours: the time
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word),
                                       now + 3 * PBL_SEC_PER_HOUR, 30, today, false);
  pbl_test_assert_str_eq(number, "3:00");
  pbl_test_assert_str_eq(word, "PM");

  // started a minute ago, mostly still to come
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word),
                                       now - PBL_SEC_PER_MIN, 60, today, false);
  pbl_test_assert_str_eq(word, "Now");

  // mostly past, started under a minute ago
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word), now - 10, 0,
                                       today, false);
  pbl_test_assert_str_eq(word, "Now");

  // past: the time it started
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word),
                                       now - 2 * PBL_SEC_PER_HOUR, 30, today, false);
  pbl_test_assert_str_eq(number, "10:00");
  pbl_test_assert_str_eq(word, "AM");

  // last day of an event that started yesterday: its end
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word),
                                       now - PBL_SEC_PER_DAY, 26 * 60, today, false);
  pbl_test_assert_str_eq(number, "2:00");
  pbl_test_assert_str_eq(word, "PM");

  // middle day of a three day event
  clock_get_event_relative_time_string(number, sizeof(number), word, sizeof(word),
                                       now - PBL_SEC_PER_DAY, 3 * 24 * 60, today, false);
  pbl_test_assert_str_eq(word, "Today");
  pbl_test_assert_str_eq(number, "");
}

static bool s_phone_has_time64;

bool pbl_pp_session_has_capability(const struct pbl_pp_session *session,
                                   enum pbl_pp_capability capability) {
  return (capability == PBL_PP_CAP_TIME64) && s_phone_has_time64;
}

static void prv_send_set_timezone(uint8_t cmd, uint64_t utc, size_t time_size, int16_t offset_min,
                                  const char *name) {
  uint8_t msg[64];
  size_t len = 0;
  msg[len++] = cmd;
  for (int i = time_size - 1; i >= 0; i--) {
    msg[len++] = utc >> (8 * i);
  }
  msg[len++] = (uint16_t)offset_min >> 8;
  msg[len++] = offset_min;
  msg[len++] = strlen(name);
  memcpy(msg + len, name, strlen(name));
  len += strlen(name);
  pbl_pp_endpoint_0x000b.handler(NULL, msg, len);
}

PBL_TEST(clock, endpoint_set_time_32_and_64_bit) {
  fake_rtc_init(0, 0);
  tz_storage_clear();
  clock_init();

  // 2040-06-01 00:00:00 UTC, past 2038 as unsigned 32 bits
  prv_send_set_timezone(0x03, 2222164800u, 4, 120, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == 2222164800LL);
  pbl_test_assert(clock_is_timezone_set());
  pbl_test_assert_eq(pbl_tz_gmtoff(), 3600);
  pbl_test_assert(pbl_tz_is_dst(pbl_realtime()));

  // 2200-01-01 00:00:00 UTC, past 2106
  const time_t t2200 = 7258118400LL;
  prv_send_set_timezone(0x05, t2200, 8, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == t2200);
  pbl_test_assert_eq(pbl_tz_gmtoff(), 3600);
  pbl_test_assert(!pbl_tz_is_dst(pbl_realtime()));

  // Truncated or overlong messages are ignored
  const uint8_t short_msg[] = {0x05, 0, 0, 0, 0, 0x84, 0x7f, 0x0c, 0x00};
  pbl_pp_endpoint_0x000b.handler(NULL, short_msg, sizeof(short_msg));
  pbl_test_assert(pbl_realtime() == t2200);
  uint8_t long_name[1 + 8 + 2 + 1 + 40] = {0x05, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 40};
  pbl_pp_endpoint_0x000b.handler(NULL, long_name, sizeof(long_name));
  pbl_test_assert(pbl_realtime() == t2200);

  // Negative times and ones past year 9999 (e.g. milliseconds) are ignored
  prv_send_set_timezone(0x05, (uint64_t)-1LL, 8, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == t2200);
  prv_send_set_timezone(0x05, 1700000000000ULL, 8, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == t2200);
  prv_send_set_timezone(0x05, 253402300800ULL, 8, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == t2200);
  prv_send_set_timezone(0x05, 253402300799ULL, 8, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == 253402300799LL);
}

// Hands the endpoint an exact-size heap copy, so that a read past the message is caught
static void prv_handle_exact_size(const uint8_t *msg, size_t length) {
  uint8_t *copy = malloc(length);
  memcpy(copy, msg, length);
  pbl_pp_endpoint_0x000b.handler(NULL, copy, length);
  free(copy);
}

PBL_TEST(clock, endpoint_truncated_set_time_is_ignored) {
  fake_rtc_init(0, 1700000000);
  tz_storage_clear();
  clock_init();
  prv_reset_time_changes();

  // Set time and set timezone cut before the end of their fixed fields
  const uint8_t set_time[] = {0x02, 0x54, 0xA5, 0x3B};
  for (size_t length = 1; length <= sizeof(set_time); length++) {
    prv_handle_exact_size(set_time, length);
  }
  const uint8_t set_timezone[] = {0x03, 0x54, 0xA5, 0x3B, 0xC0, 0x00, 0x3c};
  for (size_t length = 1; length <= sizeof(set_timezone); length++) {
    prv_handle_exact_size(set_timezone, length);
  }
  // An unknown command with nothing behind it
  const uint8_t unknown[] = {0x7f};
  prv_handle_exact_size(unknown, sizeof(unknown));
  pbl_test_assert_eq(pbl_realtime(), 1700000000);
  pbl_test_assert_eq(s_num_time_changes, 0);
  pbl_test_assert(!clock_is_timezone_set());
}

PBL_TEST(clock, endpoint_set_timezone_name_length_is_bounded) {
  fake_rtc_init(0, 1700000000);
  tz_storage_clear();
  clock_init();
  prv_reset_time_changes();

  // A name length of 128 or more is negative as the int8_t the handler reads
  uint8_t negative[1 + 4 + 2 + 1 + 0x80] = {0x03, 0x54, 0xA5, 0x3B, 0xC0, 0x00, 0x3c, 0x80};
  memset(&negative[8], 'A', 0x80);
  prv_handle_exact_size(negative, sizeof(negative));

  // Longer than any region name
  uint8_t too_long[1 + 4 + 2 + 1 + TIMEZONE_NAME_LENGTH + 1] = {
    0x03, 0x54, 0xA5, 0x3B, 0xC0, 0x00, 0x3c, TIMEZONE_NAME_LENGTH + 1
  };
  memset(&too_long[8], 'A', TIMEZONE_NAME_LENGTH + 1);
  prv_handle_exact_size(too_long, sizeof(too_long));

  pbl_test_assert_eq(pbl_realtime(), 1700000000);
  pbl_test_assert_eq(s_num_time_changes, 0);
  pbl_test_assert(!clock_is_timezone_set());

  // A name of the longest length still sets the time, with the offset of an unknown region
  uint8_t longest[1 + 4 + 2 + 1 + TIMEZONE_NAME_LENGTH] = {0x03, 0x54, 0xA5, 0x3B,
                                                           0xC0, 0x00, 0x3c, TIMEZONE_NAME_LENGTH};
  memset(&longest[8], 'A', TIMEZONE_NAME_LENGTH);
  prv_handle_exact_size(longest, sizeof(longest));
  pbl_test_assert_eq(pbl_realtime(), 1420114880);
  pbl_test_assert_eq(pbl_tz_gmtoff(), 3600);
}

PBL_TEST(clock, endpoint_get_time_64_bit) {
  fake_rtc_init(0, 0);
  tz_storage_clear();
  clock_init();
  const time_t t2200 = 7258118400LL;
  pbl_realtime_set(t2200);

  const uint8_t get_time = 0x00;
  s_phone_has_time64 = false;
  pbl_pp_endpoint_0x000b.handler(NULL, &get_time, 1);
  pbl_test_assert_eq(s_sent_len, 5);
  pbl_test_assert_eq(s_sent[0], 0x01);
  const uint32_t t32 =
      ((uint32_t)s_sent[1] << 24) | (s_sent[2] << 16) | (s_sent[3] << 8) | s_sent[4];
  pbl_test_assert_eq(t32, (uint32_t)t2200);

  s_phone_has_time64 = true;
  pbl_pp_endpoint_0x000b.handler(NULL, &get_time, 1);
  pbl_test_assert_eq(s_sent_len, 9);
  pbl_test_assert_eq(s_sent[0], 0x06);
  uint64_t t64 = 0;
  for (int i = 1; i <= 8; i++) {
    t64 = (t64 << 8) | s_sent[i];
  }
  pbl_test_assert(t64 == (uint64_t)t2200);
  s_phone_has_time64 = false;
}

PBL_TEST(clock, time_the_rtc_refuses_is_not_set) {
  fake_rtc_init(0, 1700000000);
  tz_storage_clear();
  clock_init();
  prv_reset_time_changes();
  // From 2100, as the calendar RTCs
  s_rtc_limit = 4102444800LL;

  time_t t = 4102444800LL;
  pbl_test_assert_eq(prv_update_time_info_and_generate_event(&t, nullptr), -ERANGE);
  pbl_test_assert(pbl_realtime() == 1700000000);
  pbl_test_assert_eq(s_num_time_changes, 0);

  // Neither from the phone, with the timezone and its automatic id untouched
  prv_send_set_timezone(0x05, 7258118400ULL, 8, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == 1700000000);
  pbl_test_assert(!clock_is_timezone_set());
  pbl_test_assert_eq(s_automatic_timezone_id, -1);
  prv_send_set_timezone(0x03, 4102444800u, 4, 60, "Europe/Berlin");
  pbl_test_assert(pbl_realtime() == 1700000000);
  pbl_test_assert_eq(s_automatic_timezone_id, -1);
  pbl_test_assert_eq(s_num_time_changes, 0);

  t = 4102444799LL;
  pbl_test_assert_eq(prv_update_time_info_and_generate_event(&t, nullptr), 0);
  pbl_test_assert(pbl_realtime() == 4102444799LL);
}
