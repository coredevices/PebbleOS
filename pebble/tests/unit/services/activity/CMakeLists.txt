# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_activity
  MODULES settings time
  SOURCES
    pebble/apps/common/applib/health_service.c
    pebble/apps/common/services/activity/activity.c
    pebble/apps/common/services/activity/activity_metrics.c
    pebble/apps/common/services/activity/activity_sessions.c
    pebble/apps/common/services/activity/activity_calculators.c
    pebble/apps/common/services/activity/hr_util.c
    pebble/apps/normal/shell/normal/prefs.c
    pebble/tests/unit/support/stubs/stubs_system_resource.c
    pebble/tests/unit/support/fakes/fake_accel_service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  DEFINES
    CAPABILITY_HAS_HEALTH_TRACKING=1
    CONFIG_ALS_BITS=12
    CONFIG_SERVICE_HRM
    CONFIG_SERVICE_ACTIVITY
    CONFIG_SERVICE_ACTIVITY_BATCH_SAMPLES=25
    CONFIG_SERVICE_LIGHT_DARK_THRESHOLD=0
    CONFIG_SERVICE_ACCEL_MANAGER_DEFAULT_SENSITIVITY=55
  FUZZ
)

pebble_unit_test(test_activity_insights
  MODULES settings time rand
  SOURCES
    pebble/apps/common/services/activity/activity_insights.c
    pebble/apps/common/services/activity/insights_settings.c
    pebble/apps/common/services/timeline/attribute.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_kernel_services_notifications.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/normal/system/workout/utils.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
  DEFINES CONFIG_SERVICE_HRM
)

pebble_unit_test(test_kraepelin_algorithm
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/services/activity/step_samples.c
    pebble/tests/unit/services/activity/sleep_samples_v1.c
    pebble/tests/unit/services/activity/kraepelin_reference/fourier.c
    pebble/tests/unit/services/activity/kraepelin_reference/helper_worker.c
    pebble/tests/unit/services/activity/kraepelin_reference/ProjectK_worker.c
    pebble/tests/unit/services/activity/kraepelin_reference/raw_stats.c
  MODULES kraepelin
)

pebble_unit_test(test_activity_algorithm_kraepelin
  MODULES settings time
  SOURCES
    pebble/apps/common/services/activity/kraepelin/activity_algorithm_kraepelin.c
    pebble/tests/unit/support/fakes/fake_accel_service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES
    CONFIG_SERVICE_HRM
    CONFIG_SERVICE_ACTIVITY_SLEEP_MAX_MINUTE_SCORE=330
    CONFIG_SERVICE_ACTIVITY_SLEEP_MIN_VALID_VMC=20
    CONFIG_SERVICE_ACTIVITY_SLEEP_MAX_AVG_VMC=180
    CONFIG_SERVICE_ACTIVITY_NOT_WORN_MIN_WORN_VMC=4
    CONFIG_SERVICE_ACTIVITY_NOT_WORN_MAX_LOW_VMC_RUN_M=180
)

pebble_unit_test(test_health_util
  SOURCES
    pebble/apps/common/services/activity/health_util.c
)

pebble_unit_test(test_hr_util
  SOURCES
    pebble/apps/common/services/activity/hr_util.c
)

pebble_unit_test(test_stroke_counter
  SOURCES
    pebble/apps/common/services/activity/stroke_counter.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/backstroke.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/backstroke_2.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/breaststroke.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/butterfly.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/butterfly_2.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/freestyle.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/freestyle_shaking.c
    pebble/tests/unit/support/fixtures/activity/swim_samples/out_of_the_pool.c
)

pebble_unit_test(test_workout_service
  SOURCES
    pebble/apps/common/services/activity/activity_calculators.c
    pebble/apps/common/services/activity/hr_util.c
    pebble/apps/common/services/activity/stroke_counter.c
    pebble/apps/common/services/activity/workout_service.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_SERVICE_HRM CONFIG_SERVICE_TOUCH
)

pebble_unit_test(test_health_events
  SOURCES
    pebble/apps/common/services/activity/health_events.c
  FUZZ
)

pebble_unit_test(test_activity_calculators
  SOURCES
    pebble/apps/common/services/activity/activity_calculators.c
)

pebble_unit_test(test_health_permission
  SOURCES
    pebble/apps/common/services/activity/health_permission.c
    pebble/apps/common/services/blob_db/app_db.c
    pebble/tests/unit/support/fakes/fake_settings.c
  DEFINES CONFIG_SERVICE_ACTIVITY
  FUZZ
)
