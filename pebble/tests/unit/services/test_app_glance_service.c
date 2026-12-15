/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/kernel/time.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/applib/app_glance.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/services/app_glances/app_glance_service.h>
#include <pebble/services/blob_db/app_glance_db.h>
#include <pebble/services/blob_db/app_glance_db_private.h>
#include <resource/resource_ids.auto.h>

// Fakes
////////////////////////////////////////////////////////////////

#include <fake_settings.h>

// Stubs
////////////////////////////////////////////////////////////////

int pbl_fs_unlink(const char *path) {
  fake_settings_reset();
  return 0;
}

#define APP_GLANCE_TEST_UUID                                                                       \
  (UuidMake(0x3d, 0xc6, 0xb9, 0x4c, 0x4, 0x2, 0x48, 0xf4, 0xbe, 0x14, 0x81, 0x17, 0xf1, 0xa, 0xa9, \
            0xc4))

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(app_glance_service) {
  fake_settings_reset();
  app_glance_db_init();
  app_glance_service_init();
}

void app_glance_db_deinit(void);

PBL_TEST_TEARDOWN(app_glance_service) {
  app_glance_db_deinit();
}

static void prv_check_expected_slice_data(const AppGlanceSliceInternal *expected_slice_data,
                                          time_t time) {
  // Set the current time to the provided time
  pbl_realtime_set(time);

  AppGlanceSliceInternal slice_out;
  if (expected_slice_data) {
    // Request the current slice from the glance, expecting it to return true
    pbl_test_assert(app_glance_service_get_current_slice(&APP_GLANCE_TEST_UUID, &slice_out));
    // Check that it matches the slice data we expect
    pbl_test_assert_mem_eq(&slice_out, expected_slice_data, sizeof(AppGlanceSliceInternal));
  } else {
    // Check that requesting the current slice returns false
    pbl_test_assert(!app_glance_service_get_current_slice(&APP_GLANCE_TEST_UUID, &slice_out));
  }
}

PBL_TEST(app_glance_service, get_current_slice_basic) {
  AppGlanceSliceInternal slice_out;

  // Requesting the current slice with a NULL UUID should return false
  pbl_test_assert(!app_glance_service_get_current_slice(nullptr, &slice_out));

  // Requesting the current slice with an invalid UUID should return false
  pbl_test_assert(!app_glance_service_get_current_slice(&UUID_INVALID, &slice_out));

  // Requesting the current slice with a NULL slice_out argument should return false
  pbl_test_assert(!app_glance_service_get_current_slice(&APP_GLANCE_TEST_UUID, nullptr));

  // Insert a glance
  const AppGlance glance = (AppGlance){
    .num_slices = 1,
    .slices = {
      {
        .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_AIRPLANE,
          .template_string = "Test subtitle",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &glance), 0);

  // This is the slice we expect to get when we request the current slice
  // Note that we don't expect the pointer to the slice but rather the data behind the pointer
  const AppGlanceSliceInternal *expected_slice_data = &glance.slices[0];

  // Since there's only one slice in the glance, check that we get it 100 seconds before its
  // expiration time
  prv_check_expected_slice_data(expected_slice_data, expected_slice_data->expiration_time - 100);

  // Check that we get back nothing for the current slice if we set the time to exactly when the
  // only slice in the glance expires
  prv_check_expected_slice_data(nullptr, expected_slice_data->expiration_time);
}

PBL_TEST(app_glance_service, get_current_slice_from_glance_with_multiple_unsorted_slices) {
  // Insert a glance with multiple, unsorted slices
  // Note that the expiration time for each of these are a minimum of 10 seconds apart
  const AppGlance glance = (AppGlance){
    .num_slices = 2,
    .slices = {
      {
        .expiration_time = 1464734504, // (Tue, 31 May 2016 22:41:44 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle =
            {
              .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_BLUETOOTH_ALT,
              .template_string = "Test subtitle 2",
            },
      },
      {
        .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_AIRPLANE,
          .template_string = "Test subtitle 1",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &glance), 0);

  // This is the slice we expect to get when we request the current slice
  // Note that we don't expect the pointer to the slice but rather the data behind the pointer
  const AppGlanceSliceInternal *expected_slice_data = &glance.slices[1];

  // Set the current time to 5 seconds before the slice we expect to get back expires and check
  // that we get it
  prv_check_expected_slice_data(expected_slice_data, expected_slice_data->expiration_time - 5);

  // Try again for the next slice that expires
  expected_slice_data = &glance.slices[0];
  prv_check_expected_slice_data(expected_slice_data, expected_slice_data->expiration_time - 5);

  // Finally, check that after all slices have expired we get back nothing for the current slice
  prv_check_expected_slice_data(nullptr, expected_slice_data->expiration_time);
}

PBL_TEST(app_glance_service, slice_with_no_expiration) {
  // Insert a glance with multiple, unsorted slices
  // Note that the expiration time for each of these are a minimum of 10 seconds apart
  const AppGlance glance = (AppGlance){
    .num_slices = 2,
    .slices = {
      {
        .expiration_time = APP_GLANCE_SLICE_NO_EXPIRATION,
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle =
            {
              .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_AIRPLANE,
              .template_string = "Test subtitle 2",
            },
      },
      {
        .expiration_time = 1464734504, // (Tue, 31 May 2016 22:41:44 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_BLUETOOTH_ALT,
          .template_string = "Test subtitle 1",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &glance), 0);

  // We expect the slice with the defined expiration time when we request the current slice
  // Note that we don't expect the pointer to the slice but rather the data behind the pointer
  const AppGlanceSliceInternal *expiring_slice_data = &glance.slices[1];

  // Set the current time to 5 seconds before the slice we expect to get back expires and check
  // that we get it
  prv_check_expected_slice_data(expiring_slice_data, expiring_slice_data->expiration_time - 5);

  // Check that we get the slice that never expires 5 seconds after the expiring slice expires
  const AppGlanceSliceInternal *no_expire_slice_data = &glance.slices[0];
  prv_check_expected_slice_data(no_expire_slice_data, expiring_slice_data->expiration_time + 5);

  // Check that going super far into the future still returns the slice with no expiration time
  prv_check_expected_slice_data(no_expire_slice_data,
                                expiring_slice_data->expiration_time + 9999999);
}

PBL_TEST(app_glance_service, slices_expiring_decades_ahead) {
  const time_t now = 1464734484; // (Tue, 31 May 2016 22:41:24 GMT)
  // 100 and 170 years ahead, past what an int difference holds
  const AppGlance glance = (AppGlance){
    .num_slices = 2,
    .slices = {
      {
        .expiration_time = now + 170LL * 365 * PBL_SEC_PER_DAY,
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle =
            {
              .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_BLUETOOTH_ALT,
              .template_string = "Test subtitle 2",
            },
      },
      {
        .expiration_time = now + 100LL * 365 * PBL_SEC_PER_DAY,
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_AIRPLANE,
          .template_string = "Test subtitle 1",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &glance), 0);

  prv_check_expected_slice_data(&glance.slices[1], now);
  prv_check_expected_slice_data(&glance.slices[0], glance.slices[1].expiration_time);
  prv_check_expected_slice_data(nullptr, glance.slices[0].expiration_time);
}
