/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/time.h>
#include <pbl/settings/settings.h>
#include <pbl/util/size.h>

#include <fake_settings.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/health_db.h>

// Stubs
////////////////////////////////////////////////////////////////
#include <pbl/util/time.h>
#include <pbl/util/units.h>

int pbl_fs_unlink(const char *path) {
  fake_settings_reset();
  return 0;
}

int blob_db_insert(BlobDBId db_id, const uint8_t *key, int key_len, const uint8_t *val,
                   int val_len) {
  return pbl_settings_set(nullptr, key, key_len, val, val_len);
}

uint64_t pbl_uptime_ticks(void) {
  return 0;
}

// Fakes
////////////////////////////////////////////////////////////////
#define NOW 1471269600 // Mon, 15 Aug 2016 14:00:00 GMT
static time_t s_now = NOW;
time_t pbl_realtime(void) {
  return s_now;
}

bool activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history) {
  *history = 0;
  return true;
}

int s_metric_updated_count = 0;
void activity_metrics_prv_set_metric(ActivityMetric metric, enum pbl_weekday day, int32_t value) {
  printf("s_metric_updated_count: %d\n", s_metric_updated_count);
  s_metric_updated_count++;
}

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(health_db) {
  s_now = NOW;
  fake_settings_reset();
  health_db_init();
  s_metric_updated_count = 0;
}

PBL_TEST_TEARDOWN(health_db) {
}

// Dummy Data
////////////////////////////////////////////////////////////////

#define NUM_CURRENT_MOVEMENT_METRICS 5
#define NUM_CURRENT_SLEEP_METRICS    4
#define NUM_CURRENT_HR_ZONE_METRICS  3

typedef enum MovementDataFields {
  MD_Version,
  MD_Timestamp,
  MD_Steps,
  MD_ActiveKCalories,
  MD_RestingKCalories,
  MD_Distance,
  MD_ActiveTime
} MovementDataFields;

static uint32_t s_movement_data[] = {
  1,    // Version
  NOW,  // Timestamp
  1234, // Steps
  1111, // Active K Calories
  2222, // Resting K Calories
  3333, // Distance
  4444, // Active Time
};

static uint32_t s_old_movement_data[] = {
  1, // Version
  NOW - (7 * PBL_SEC_PER_DAY),
  1234, // Steps
  1111, // Active K Calories
  2222, // Resting K Calories
  3333, // Distance
  4444, // Active Time
};

static uint32_t s_future_movement_data[] = {
  1, // Version
  NOW + PBL_SEC_PER_DAY,
  1234, // Steps
  1111, // Active K Calories
  2222, // Resting K Calories
  3333, // Distance
  4444, // Active Time
};

typedef enum SleepDataFields {
  SD_Version,
  SD_Timestamp,
  SD_SleepDuration,
  SD_DeepSleepDuration,
  SD_FallAsleepTime,
  SD_WakeupTime,
  SD_TypicalSleepDuration,
  SD_TypicalDeepSleepDuration,
  SD_TypicalFallAsleepTime,
  SD_TypicalWakeupTime,
} SleepDataFields;

static uint32_t s_sleep_data[] = {
  1,    // Version
  NOW,  // Timestamp
  1234, // Sleep Duration
  1111, // Deep Sleep Duration
  2222, // Fall Asleep Time
  3333, // Wakeup Time
  4444, // Active Time

  5555, // Typical sleep duration
  6666, // Typical deep sleep duration
  7777, // Typical fall asleep time
  8888, // Typical wakeup time
};

static uint32_t s_old_sleep_data[] = {
  1, // Version
  NOW - (7 * PBL_SEC_PER_DAY),
  1234, // Sleep Duration
  1111, // Deep Sleep Duration
  2222, // Fall Asleep Time
  3333, // Wakeup Time
  4444, // Active Time

  5555, // Typical sleep duration
  6666, // Typical deep sleep duration
  7777, // Typical fall asleep time
  8888, // Typical wakeup time
};

static uint32_t s_invalid_sleep_data[] = {
  5,    // Version
  NOW,  // Timestamp
  1234, // Sleep Duration
  1111, // Deep Sleep Duration
  2222, // Fall Asleep Time
  3333, // Wakeup Time
  4444, // Active Time

  5555, // Typical sleep duration
  6666, // Typical deep sleep duration
  7777, // Typical fall asleep time
  8888, // Typical wakeup time
};

static uint32_t s_hr_zone_data[] = {
  1,   // Version
  NOW, // Timestamp
  3,   // Number of zones
  60,  // Minutes in zone 1
  30,  // Minutes in zone 2
  15,  // Minutes in zone 3
};

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(health_db, blob_db_api) {
  const char *key = "monday_sleepData";

  // insert one
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);

  // check
  int32_t val_out;
  pbl_test_assert(
      health_db_get_typical_value(ActivityMetricSleepTotalSeconds, PBL_MONDAY, &val_out));
  pbl_test_assert_eq(val_out, s_sleep_data[SD_TypicalSleepDuration]);

  // delete
  pbl_test_assert_eq(health_db_delete((uint8_t *)key, strlen(key)), 0);

  // check
  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricSleepTotalSeconds, PBL_MONDAY, &val_out));

  // insert again
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);

  // check
  pbl_test_assert(
      health_db_get_typical_value(ActivityMetricSleepTotalSeconds, PBL_MONDAY, &val_out));
  pbl_test_assert_eq(val_out, s_sleep_data[SD_TypicalSleepDuration]);

  // flush
  pbl_test_assert_eq(health_db_flush(), 0);

  // check
  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricSleepTotalSeconds, PBL_MONDAY, &val_out));

  // insert something with an older version (this will succeed)
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_invalid_sleep_data,
                                      sizeof(s_sleep_data)),
                     0);
  // check
  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricSleepTotalSeconds, PBL_MONDAY, &val_out));
}

PBL_TEST(health_db, movement_data) {
  const char *key = "monday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_movement_data,
                                      sizeof(s_movement_data)),
                     0);

  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_MOVEMENT_METRICS);

  // check typicals (not stored)
  int32_t val_out;

  pbl_test_assert(!health_db_get_typical_value(ActivityMetricStepCount, PBL_MONDAY, &val_out));

  pbl_test_assert(!health_db_get_typical_value(ActivityMetricActiveSeconds, PBL_MONDAY, &val_out));

  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricRestingKCalories, PBL_MONDAY, &val_out));

  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricActiveKCalories, PBL_MONDAY, &val_out));

  pbl_test_assert(!health_db_get_typical_value(ActivityMetricDistanceMeters, PBL_MONDAY, &val_out));
}

PBL_TEST(health_db, sleep_data) {
  const char *key = "monday_sleepData";
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);

  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_SLEEP_METRICS);

  // check typicals
  int32_t val_out;

  pbl_test_assert(
      health_db_get_typical_value(ActivityMetricSleepTotalSeconds, PBL_MONDAY, &val_out));
  pbl_test_assert_eq(val_out, s_sleep_data[SD_TypicalSleepDuration]);

  pbl_test_assert(
      health_db_get_typical_value(ActivityMetricSleepRestfulSeconds, PBL_MONDAY, &val_out));
  pbl_test_assert_eq(val_out, s_sleep_data[SD_TypicalDeepSleepDuration]);

  pbl_test_assert(
      health_db_get_typical_value(ActivityMetricSleepEnterAtSeconds, PBL_MONDAY, &val_out));
  pbl_test_assert_eq(val_out, s_sleep_data[SD_TypicalFallAsleepTime]);

  pbl_test_assert(
      health_db_get_typical_value(ActivityMetricSleepExitAtSeconds, PBL_MONDAY, &val_out));
  pbl_test_assert_eq(val_out, s_sleep_data[SD_TypicalWakeupTime]);
}

PBL_TEST(health_db, hr_zone_data) {
  const char *key = "monday_heartRateZoneData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_hr_zone_data,
                                      sizeof(s_hr_zone_data)),
                     0);

  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_HR_ZONE_METRICS);

  // check typicals (not stored)
  int32_t val_out;

  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricHeartRateZone1Minutes, PBL_MONDAY, &val_out));
  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricHeartRateZone2Minutes, PBL_MONDAY, &val_out));
  pbl_test_assert(
      !health_db_get_typical_value(ActivityMetricHeartRateZone3Minutes, PBL_MONDAY, &val_out));
}

PBL_TEST(health_db, step_averages) {
  const struct {
    const char *key;
    const char *val;
  } entries[] = {
    {
      .key = "sunday_steps",
      .val =
          "l4tHpFsFGE6UINneFPMnf2lgINlYuXlDS6xh6vizK9jbDen5mHQgWF6E8jOzBVnEdV0j2DNOzONfJbsWoSWH0QoQpPmm1NSW"
          "l4tHpFsFGE6UINneFPMnf2lgINlYuXlDS6xh6vizK9jbDen5mHQgWF6E8jOzBVnEdV0j2DNOzONfJbsWoSWH0QoQpPmm1NSW",
    },
    {
      .key = "monday_steps",
      .val =
          "Rhgc3Q7ajjydH8CA9qxVJH0FpVDjdGwwoKCLE2F55x62EZZ6MCIjUMynVq13U8vOHhaWoygDf0zwOIdAEUOrZRwvJmYVzW7J"
          "Rhgc3Q7ajjydH8CA9qxVJH0FpVDjdGwwoKCLE2F55x62EZZ6MCIjUMynVq13U8vOHhaWoygDf0zwOIdAEUOrZRwvJmYVzW7J",
    },
    {
      .key = "tuesday_steps",
      .val =
          "V6PrBVc4suqCYjLceUl6a1UXYO8qwL5w3WZY00KeGoHAcuST7OxGnMBVCEskty0q4OIdTeyyZOljrGif09kZOFldu3BjJqJO"
          "V6PrBVc4suqCYjLceUl6a1UXYO8qwL5w3WZY00KeGoHAcuST7OxGnMBVCEskty0q4OIdTeyyZOljrGif09kZOFldu3BjJqJO",
    },
    {
      .key = "wednesday_steps",
      .val =
          "wufD6hzhFUrkZkLObfn2dFKUDs0kNNWp6CFiS2XBS3spSFDQUnFLuxWPEq7Dql2HjdkVobMcOA8DiOcanhZvziN6hbteMbg8"
          "wufD6hzhFUrkZkLObfn2dFKUDs0kNNWp6CFiS2XBS3spSFDQUnFLuxWPEq7Dql2HjdkVobMcOA8DiOcanhZvziN6hbteMbg8",
    },
    {
      .key = "thursday_steps",
      .val =
          "FXKAfWwOueL4jLJfZRxzINDITxaThvFIpOrzYfgPVmqbbYoCZKkKkbgyvP1UaCEstr9WjptLszgMocgGSEsqmoipqqWdk7dq"
          "FXKAfWwOueL4jLJfZRxzINDITxaThvFIpOrzYfgPVmqbbYoCZKkKkbgyvP1UaCEstr9WjptLszgMocgGSEsqmoipqqWdk7dq",
    },
    {
      .key = "friday_steps",
      .val =
          "uxFhoWTzJxDOmyBX2g3n7wdoPKxeleBR7iwKGn7utn8qTEj0tB7aw65EEFZ5QldgAkg6lctSmamf2p95l2CpHXNgVL22hQFx"
          "uxFhoWTzJxDOmyBX2g3n7wdoPKxeleBR7iwKGn7utn8qTEj0tB7aw65EEFZ5QldgAkg6lctSmamf2p95l2CpHXNgVL22hQFx",
    },
    {
      .key = "saturday_steps",
      .val =
          "SSxw7WtwGnhobAOXwqbvGDDwElpRG6cll8CwM9Wysh01Mj0aFWxEVN0z5w7yQHt8bwiWVabrMeUUAek2J5zCoXiGIkav4cW8"
          "SSxw7WtwGnhobAOXwqbvGDDwElpRG6cll8CwM9Wysh01Mj0aFWxEVN0z5w7yQHt8bwiWVabrMeUUAek2J5zCoXiGIkav4cW8",
    },
  };

  for (int i = 0; i < PBL_ARRAY_SIZE(entries); ++i) {
    pbl_test_assert_eq(health_db_insert((uint8_t *)entries[i].key, strlen(entries[i].key),
                                        (uint8_t *)entries[i].val, strlen(entries[i].val)),
                       0);

    ActivityMetricAverages averages;
    health_db_get_typical_step_averages(i, &averages);

    int idx = i * 10;
    uint16_t val_expected = ((uint16_t *)entries[i].val)[idx];
    pbl_test_assert_eq(averages.average[idx], val_expected);
  }
}

PBL_TEST(health_db, monthly_averages) {
  int32_t val_out;

  const char *average_step_key = "average_dailySteps";
  int32_t average_steps_val = 123456;
  pbl_test_assert_eq(health_db_insert((uint8_t *)average_step_key, strlen(average_step_key),
                                      (uint8_t *)&average_steps_val, sizeof(average_steps_val)),
                     0);

  pbl_test_assert(health_db_get_monthly_average_value(ActivityMetricStepCount, &val_out));
  pbl_test_assert_eq(val_out, average_steps_val);

  const char *average_sleep_key = "average_sleepDuration";
  int32_t average_sleep_val = 654321;
  pbl_test_assert_eq(health_db_insert((uint8_t *)average_sleep_key, strlen(average_sleep_key),
                                      (uint8_t *)&average_sleep_val, sizeof(average_sleep_val)),
                     0);

  pbl_test_assert(health_db_get_monthly_average_value(ActivityMetricSleepTotalSeconds, &val_out));
  pbl_test_assert_eq(val_out, average_sleep_val);
}

PBL_TEST(health_db, notify_listeners) {
  char *key;

  s_metric_updated_count = 0;
  key = "tuesday_sleepData";
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_SLEEP_METRICS);

  s_metric_updated_count = 0;
  key = "wednesday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_movement_data,
                                      sizeof(s_movement_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_MOVEMENT_METRICS);

  s_metric_updated_count = 0;
  key = "thursday_sleepData";
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_SLEEP_METRICS);

  s_metric_updated_count = 0;
  key = "friday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_movement_data,
                                      sizeof(s_movement_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_MOVEMENT_METRICS);

  s_metric_updated_count = 0;
  key = "saturday_sleepData";
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_SLEEP_METRICS);

  s_metric_updated_count = 0;
  key = "sunday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_movement_data,
                                      sizeof(s_movement_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_MOVEMENT_METRICS);

  s_metric_updated_count = 0;
  key = "monday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_movement_data,
                                      sizeof(s_movement_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_MOVEMENT_METRICS);

  s_metric_updated_count = 0;
  key = "monday_sleepData";
  pbl_test_assert_eq(
      health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
      0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_SLEEP_METRICS);

  // Test inserting something which is more than a week old.
  // We shouldn't update our internal storage
  s_metric_updated_count = 0;
  key = "monday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_old_movement_data,
                                      sizeof(s_old_movement_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, 0);

  s_metric_updated_count = 0;
  key = "monday_sleepData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)s_old_sleep_data,
                                      sizeof(s_old_sleep_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, 0);

  // Insert something which has a future timestamp
  s_metric_updated_count = 0;
  key = "monday_movementData";
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key),
                                      (uint8_t *)s_future_movement_data, sizeof(s_movement_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, 0);
}

// The phone sends the last processed time as 32 bits; it is placed relative to the current time
PBL_TEST(health_db, timestamps_past_2106) {
  // Mon, 1 Jan 2200 14:00:00 GMT
  s_now = 7258168800LL;
  uint32_t data[PBL_ARRAY_SIZE(s_movement_data)];
  memcpy(data, s_movement_data, sizeof(data));
  char *key = "monday_movementData";

  data[1] = (uint32_t)s_now;
  s_metric_updated_count = 0;
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)data, sizeof(data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_MOVEMENT_METRICS);

  data[1] = (uint32_t)(s_now - 7 * PBL_SEC_PER_DAY);
  s_metric_updated_count = 0;
  pbl_test_assert_eq(health_db_insert((uint8_t *)key, strlen(key), (uint8_t *)data, sizeof(data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, 0);
}

// A heap block of the exact size, so that a read past the key or the value is caught
static uint8_t *prv_exact_size(const void *data, size_t length) {
  uint8_t *copy = malloc(length);
  memcpy(copy, data, length);
  return copy;
}

// The phone sends keys without a terminator
PBL_TEST(health_db, key_is_not_terminated) {
  const char *key_str = "monday_sleepData";
  const int key_len = strlen(key_str);
  uint8_t *key = prv_exact_size(key_str, key_len);

  pbl_test_assert_eq(health_db_insert(key, key_len, (uint8_t *)s_sleep_data, sizeof(s_sleep_data)),
                     0);
  pbl_test_assert_eq(s_metric_updated_count, NUM_CURRENT_SLEEP_METRICS);
  pbl_test_assert_eq(health_db_get_len(key, key_len), sizeof(s_sleep_data));
  pbl_test_assert_eq(health_db_delete(key, key_len), 0);
  free(key);

  // No underscore within the key
  key = prv_exact_size("monday", 6);
  pbl_test_assert_eq(health_db_insert(key, 6, (uint8_t *)s_movement_data, sizeof(s_movement_data)),
                     -EINVAL);
  uint8_t value[4];
  pbl_test_assert_eq(health_db_read(key, 6, value, sizeof(value)), -EINVAL);
  free(key);

  // Longer than any key the watch reads
  const char *long_key = "monday_movementData_and_then_some";
  pbl_test_assert_eq(health_db_insert((const uint8_t *)long_key, strlen(long_key),
                                      (uint8_t *)s_movement_data, sizeof(s_movement_data)),
                     -EINVAL);
}

// A value shorter than what its key stands for is not read as one
PBL_TEST(health_db, short_values_are_not_read_past) {
  const char *keys[] = {"monday_movementData", "monday_sleepData", "monday_heartRateZoneData"};
  const uint32_t *values[] = {s_movement_data, s_sleep_data, s_hr_zone_data};
  // The sizes the watch reads them as: 7, 10 and 6 words
  const size_t sizes[] = {28, 40, 24};

  for (size_t i = 0; i < PBL_ARRAY_SIZE(keys); i++) {
    for (size_t size = sizeof(uint32_t); size < sizes[i]; size += sizeof(uint32_t)) {
      uint8_t *value = prv_exact_size(values[i], size);
      s_metric_updated_count = 0;
      pbl_test_assert_eq(health_db_insert((const uint8_t *)keys[i], strlen(keys[i]), value, size),
                         0);
      pbl_test_assert_eq(s_metric_updated_count, 0);
      free(value);
    }
    // Whole, it is
    uint8_t *value = prv_exact_size(values[i], sizes[i]);
    s_metric_updated_count = 0;
    pbl_test_assert_eq(health_db_insert((const uint8_t *)keys[i], strlen(keys[i]), value, sizes[i]),
                       0);
    pbl_test_assert(s_metric_updated_count > 0);
    free(value);
  }
}
