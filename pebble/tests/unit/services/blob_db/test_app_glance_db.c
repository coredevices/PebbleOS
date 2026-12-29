/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/util/uuid.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/app_glance.h>
#include <pebble/apps/system/app_fetch_ui.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/services/app_glances/app_glance_service.h>
#include <pebble/services/blob_db/app_glance_db.h>
#include <pebble/services/blob_db/app_glance_db_private.h>
#include <resource/resource_ids.auto.h>

// Fakes
////////////////////////////////////////////////////////////////

#include <fake_rtc.h>
#include <fake_settings.h>

// Stubs
////////////////////////////////////////////////////////////////

int pbl_fs_unlink(const char *path) {
  fake_settings_reset();
  return 0;
}

static bool s_app_cache_entry_exists = true;
bool app_cache_entry_exists(AppInstallId app_id) {
  return s_app_cache_entry_exists;
}

FAKE_VALUE_FUNC(int, app_cache_app_launched, AppInstallId);

static AppInstallId s_app_install_id = 1;
AppInstallId app_install_get_id_for_uuid(const Uuid *uuid) {
  if (!uuid) {
    return INSTALL_ID_INVALID;
  }
  return s_app_install_id;
}

bool app_install_id_from_system(AppInstallId id) {
  return (id < INSTALL_ID_INVALID);
}

bool app_install_id_from_app_db(AppInstallId id) {
  return (id > INSTALL_ID_INVALID);
}

#define APP_GLANCE_TEST_UUID                                                                       \
  (UuidMake(0x3d, 0xc6, 0xb9, 0x4c, 0x4, 0x2, 0x48, 0xf4, 0xbe, 0x14, 0x81, 0x17, 0xf1, 0xa, 0xa9, \
            0xc4))

static const uint8_t s_app_glance_basic[] = {
  // Version
  APP_GLANCE_DB_CURRENT_VERSION,
  // Creation time
  0x14,
  0x13,
  0x4E,
  0x57, // 1464734484 (Tue, 31 May 2016 22:41:24 GMT)

  // Slice 1
  0x22,
  0x00, // Total size
  0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
  0x03, // Number of attributes
  // Slice Attributes
  0x25, // Attribute ID - AttributeIdTimestamp
  0x04,
  0x00, // Attribute Length
  // Slice expiration time:
  0x94,
  0x64,
  0x4F,
  0x57, // 1464820884 (Wed, 1 June 2016 22:41:24 GMT)
  0x30, // Attribute ID - AttributeIdIcon
  0x04,
  0x00, // Attribute Length
  // Slice icon resource ID:
  0x69,
  0x00,
  0x00,
  0x00, //
  0x2F, // Attribute ID - AttributeIdSubtitleTemplateString
  0x0D,
  0x00, // Attribute Length
  // Slice subtitle:
  'T',
  'e',
  's',
  't',
  ' ',
  's',
  'u',
  'b',
  't',
  'i',
  't',
  'l',
  'e',
};

// Note that `APP_GLANCE_DB_MAX_SLICES_PER_GLANCE` is reduced for the unit tests!
static const uint8_t s_app_glance_with_too_many_slices[] = {
  // Version
  APP_GLANCE_DB_CURRENT_VERSION,
  // Creation time
  0x14,
  0x13,
  0x4E,
  0x57, // 1464734484 (Tue, 31 May 2016 22:41:24 GMT)

  // Slice 1
  0x0B,
  0x00, // Total size
  0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
  0x01, // Number of attributes
  // Slice Attributes
  0x25, // Attribute ID - AttributeIdTimestamp
  0x04,
  0x00, // Attribute Length
  // Slice expiration time:
  0x94,
  0x64,
  0x4F,
  0x57, // 1464820884 (Wed, 1 June 2016 22:41:24 GMT)

  // Slice 2
  0x0B,
  0x00, // Total size
  0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
  0x01, // Number of attributes
  // Slice Attributes
  0x25, // Attribute ID - AttributeIdTimestamp
  0x04,
  0x00, // Attribute Length
  // Slice expiration time:
  0x95,
  0x64,
  0x4F,
  0x57, // 1464820884 (Wed, 1 June 2016 22:41:25 GMT)

  // Slice 3
  0x0B,
  0x00, // Total size
  0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
  0x01, // Number of attributes
  // Slice Attributes
  0x25, // Attribute ID - AttributeIdTimestamp
  0x04,
  0x00, // Attribute Length
  // Slice expiration time:
  0x96,
  0x64,
  0x4F,
  0x57, // 1464820884 (Wed, 1 June 2016 22:41:26 GMT)
};

static const uint8_t s_app_glance_with_invalid_slice_total_sizes[] = {
  // Version
  APP_GLANCE_DB_CURRENT_VERSION,
  // Creation time
  0x14,
  0x13,
  0x4E,
  0x57, // 1464734484 (Tue, 31 May 2016 22:41:24 GMT)

  // Slice 1 (valid)
  0x0B,
  0x00, // Total size
  0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
  0x01, // Number of attributes
  // Slice Attributes
  0x25, // Attribute ID - AttributeIdTimestamp
  0x04,
  0x00, // Attribute Length
  // Slice expiration time:
  0x94,
  0x64,
  0x4F,
  0x57, // 1464820884 (Wed, 1 June 2016 22:41:24 GMT)

  // Slice 2 (invalid total_size)
  0xFF,
  0x00, // Total size
  0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
  0x01, // Number of attributes
  // Slice Attributes
  0x25, // Attribute ID - AttributeIdTimestamp
  0x04,
  0x00, // Attribute Length
  // Slice expiration time:
  0x95,
  0x64,
  0x4F,
  0x57, // 1464820884 (Wed, 1 June 2016 22:41:25 GMT)
};

// Setup
////////////////////////////////////////////////////////////////

static int s_fetch_count;
static AppInstallId s_fetch_id;
static AppFetchUIArgs *s_fetch_args;
void app_manager_fetch_app(AppInstallId id, AppFetchUIArgs *fetch_args) {
  s_fetch_count++;
  s_fetch_id = id;
  s_fetch_args = fetch_args;
}

PBL_TEST_SETUP(app_glance_db) {
  s_app_cache_entry_exists = true;
  s_app_install_id = 1;
  RESET_FAKE(app_cache_app_launched);

  s_fetch_count = 0;
  fake_rtc_init(0, 0);
  fake_settings_reset();
  app_glance_db_init();
}

void app_glance_db_deinit(void);

PBL_TEST_TEARDOWN(app_glance_db) {
  app_glance_db_deinit();
}

// Blob Tests
////////////////////////////////////////////////////////////////

PBL_TEST(app_glance_db, blob_insertion_with_invalid_key_or_val_length_fails) {
  // Invalid key length should fail
  const size_t invalid_key_length = 1337;
  pbl_test_assert_eq(
      app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, invalid_key_length,
                           (uint8_t *)&s_app_glance_basic, sizeof(s_app_glance_basic)),
      -EINVAL);

  // Invalid val length should fail
  const size_t invalid_val_size = sizeof(SerializedAppGlanceHeader) - 1;
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&s_app_glance_basic, invalid_val_size),
                     -EINVAL);
}

PBL_TEST(app_glance_db, basic_glance_blob_insert_and_read) {
  const size_t glance_size = sizeof(s_app_glance_basic);

  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&s_app_glance_basic, glance_size),
                     0);
  pbl_test_assert_eq(app_glance_db_get_len((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE),
                     glance_size);

  uint8_t *glance_out = pbl_malloc(glance_size);
  pbl_test_assert_eq(
      app_glance_db_read((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE, glance_out, glance_size), 0);
  pbl_test_assert_mem_eq(glance_out, (uint8_t *)s_app_glance_basic, glance_size);
  pbl_free(glance_out);
}

PBL_TEST(app_glance_db, blob_read_with_invalid_key_length_or_null_val_out_fails) {
  // Call the basic glance blob insert test to insert the basic glance blob
  test_app_glance_db__basic_glance_blob_insert_and_read();

  const size_t glance_size = sizeof(s_app_glance_basic);
  uint8_t glance_out[glance_size];

  // Trying to read the basic glance blob back with an invalid key length should fail
  const size_t invalid_key_length = 1337;
  pbl_test_assert_eq(app_glance_db_read((uint8_t *)&APP_GLANCE_TEST_UUID, invalid_key_length,
                                        glance_out, glance_size),
                     -EINVAL);

  // Trying to read the basic glance blob back with a NULL glance_out argument should fail
  uint8_t *invalid_glance_out = nullptr;
  pbl_test_assert_eq(app_glance_db_read((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                        invalid_glance_out, glance_size),
                     -EINVAL);
}

PBL_TEST(app_glance_db, basic_glance_blob_delete) {
  // Call the basic glance blob insert test to insert the basic glance blob
  test_app_glance_db__basic_glance_blob_insert_and_read();

  // Delete the basic glance blob
  pbl_test_assert_eq(app_glance_db_delete((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE), 0);

  const size_t glance_size = sizeof(s_app_glance_basic);
  uint8_t glance_out[glance_size];

  // Trying to read the basic glance blob now should fail because it should no longer exist
  pbl_test_assert_eq(
      app_glance_db_read((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE, glance_out, glance_size),
      -ENOENT);
}

PBL_TEST(app_glance_db, delete_non_existing_blob_does_nothing) {
  // Trying to delete a glance that is not actually in the database should do nothing
  pbl_test_assert_eq(app_glance_db_delete((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE), 0);
}

PBL_TEST(app_glance_db, delete_blob_with_invalid_key_length_fails) {
  // Call the basic glance blob insert test to insert the basic glance blob
  test_app_glance_db__basic_glance_blob_insert_and_read();

  // Trying to delete the basic glance blob with an invalid key length should fail
  const size_t invalid_key_length = 1337;
  pbl_test_assert_eq(app_glance_db_delete((uint8_t *)&APP_GLANCE_TEST_UUID, invalid_key_length),
                     -EINVAL);
}

PBL_TEST(app_glance_db, glance_blob_with_older_creation_time_than_existing_not_inserted) {
  // Insert the first glance blob
  SerializedAppGlanceHeader app_glance_1 = (SerializedAppGlanceHeader){
    .version = APP_GLANCE_DB_CURRENT_VERSION,
    .creation_time = 1464734484, // Tue, 31 May 2016 22:41:24 GMT
  };
  const size_t glance_1_size = sizeof(app_glance_1);
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&app_glance_1, glance_1_size),
                     0);
  pbl_test_assert_eq(app_glance_db_get_len((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE),
                     glance_1_size);

  // Try to insert a different glance blob with an older creation time; this should fail
  SerializedAppGlanceHeader app_glance_2 = (SerializedAppGlanceHeader){
    .version = APP_GLANCE_DB_CURRENT_VERSION,
    .creation_time = 1464648084, // Mon, 30 May 2016 22:41:24 GMT
  };
  const size_t glance_2_size = sizeof(app_glance_2);
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&app_glance_2, glance_2_size),
                     -EINVAL);
}

PBL_TEST(app_glance_db, glance_blob_with_too_many_slices_inserted_but_trimmed) {
  const size_t original_glance_size = sizeof(s_app_glance_with_too_many_slices);
  const size_t excess_slices_size = 11;
  const size_t trimmed_glance_size = original_glance_size - excess_slices_size;

  // Insert the glance blob with too many slices; this should succeed
  pbl_test_assert_eq(
      app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                           (uint8_t *)&s_app_glance_with_too_many_slices, original_glance_size),
      0);
  // But the length we read back should be trimmed of the excess slices
  pbl_test_assert_eq(app_glance_db_get_len((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE),
                     trimmed_glance_size);

  // The glance blob read back from the database should match everything up to where we trimmed
  uint8_t glance_out[trimmed_glance_size];
  pbl_test_assert_eq(app_glance_db_read((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE, glance_out,
                                        trimmed_glance_size),
                     0);
  pbl_test_assert_mem_eq(glance_out, (uint8_t *)s_app_glance_with_too_many_slices,
                         trimmed_glance_size);
}

static void prv_check_invalid_version_code_blob_not_inserted(uint8_t version) {
  const SerializedAppGlanceHeader app_glance = (SerializedAppGlanceHeader){
    .version = version,
  };

  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&app_glance, sizeof(app_glance)),
                     -EINVAL);
}

PBL_TEST(app_glance_db, lower_version_blob_not_inserted) {
  for (uint8_t version = 0; version < APP_GLANCE_DB_CURRENT_VERSION; version++) {
    prv_check_invalid_version_code_blob_not_inserted(version);
  }
}

PBL_TEST(app_glance_db, higher_version_not_blob_inserted) {
  prv_check_invalid_version_code_blob_not_inserted(APP_GLANCE_DB_CURRENT_VERSION + 1);
}

static int prv_insert_dummy_glance_blob_with_size(uint16_t blob_size) {
  const uint8_t dummy_app_glance[] = {
    // Version
    APP_GLANCE_DB_CURRENT_VERSION,
    // Creation time
    0x14,
    0x13,
    0x4E,
    0x57, // 1464734484 (Tue, 31 May 2016 22:41:24 GMT)

    // Slice 1
    (uint8_t)(blob_size & 0xFF),
    (uint8_t)(blob_size >> 8), // Total size
  };
  return app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                              (uint8_t *)&dummy_app_glance, sizeof(dummy_app_glance));
}

PBL_TEST(app_glance_db, check_too_small_blob_not_inserted) {
  pbl_test_assert_eq(prv_insert_dummy_glance_blob_with_size(APP_GLANCE_DB_SLICE_MIN_SIZE - 1),
                     -EINVAL);
}

PBL_TEST(app_glance_db, check_too_large_blob_not_inserted) {
  pbl_test_assert_eq(prv_insert_dummy_glance_blob_with_size(APP_GLANCE_DB_SLICE_MAX_SIZE + 1),
                     -EINVAL);
}

PBL_TEST(app_glance_db, check_invalid_slice_total_sizes_blob_not_inserted) {
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&s_app_glance_with_invalid_slice_total_sizes,
                                          sizeof(s_app_glance_with_invalid_slice_total_sizes)),
                     -EINVAL);
}

int app_glance_db_insert_stale(const uint8_t *key, int key_len, const uint8_t *val, int val_len);

PBL_TEST(app_glance_db, read_stale_glance_blob) {
  // Force the insertion of a stale glance blob (outdated version)
  const SerializedAppGlanceHeader app_glance = (SerializedAppGlanceHeader){
    .version = APP_GLANCE_DB_CURRENT_VERSION - 1,
  };
  pbl_test_assert_eq(app_glance_db_insert_stale((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                                (uint8_t *)&app_glance, sizeof(app_glance)),
                     0);

  // Verify that trying to read the blob back fails due to it not existing
  SerializedAppGlanceHeader glance_out = {};
  pbl_test_assert_eq(app_glance_db_read((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                        (uint8_t *)&glance_out, sizeof(SerializedAppGlanceHeader)),
                     -ENOENT);
}

PBL_TEST(app_glance_db, glance_blob_with_slice_missing_expiration_time_gets_default_value) {
  const uint8_t app_glance_with_slice_missing_expiration_time[] = {
    // Version
    APP_GLANCE_DB_CURRENT_VERSION,
    // Creation time
    0x14,
    0x13,
    0x4E,
    0x57, // 1464734484 (Tue, 31 May 2016 22:41:24 GMT)

    // Slice 1
    0x1B,
    0x00, // Total size
    0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
    0x02, // Number of attributes
    // Slice Attributes
    0x30, // Attribute ID - AttributeIdIcon
    0x04,
    0x00, // Attribute Length
    // Slice icon resource ID:
    0x69,
    0x00,
    0x00,
    0x00, //
    0x2F, // Attribute ID - AttributeIdSubtitleTemplateString
    0x0D,
    0x00, // Attribute Length
    // Slice subtitle:
    'T',
    'e',
    's',
    't',
    ' ',
    's',
    'u',
    'b',
    't',
    'i',
    't',
    'l',
    'e',
  };
  const size_t app_glance_with_slice_missing_expiration_time_size =
      sizeof(app_glance_with_slice_missing_expiration_time);

  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&app_glance_with_slice_missing_expiration_time,
                                          app_glance_with_slice_missing_expiration_time_size),
                     0);

  AppGlance read_back_glance = {};
  pbl_test_assert_eq(app_glance_db_read_glance(&APP_GLANCE_TEST_UUID, &read_back_glance), 0);
  pbl_test_assert_eq(read_back_glance.slices[0].expiration_time, APP_GLANCE_SLICE_NO_EXPIRATION);
}

PBL_TEST(app_glance_db, glance_blob_with_slice_missing_subtitle_reads_as_empty) {
  // The subtitle is optional
  const uint8_t app_glance_with_slice_missing_subtitle[] = {
    // Version
    APP_GLANCE_DB_CURRENT_VERSION,
    // Creation time
    0x14,
    0x13,
    0x4E,
    0x57, // 1464734484 (Tue, 31 May 2016 22:41:24 GMT)

    // Slice 1
    0x0B,
    0x00, // Total size
    0x00, // AppGlanceSliceType - AppGlanceSliceType_IconAndSubtitle
    0x01, // Number of attributes
    // Slice Attributes
    0x30, // Attribute ID - AttributeIdIcon
    0x04,
    0x00, // Attribute Length
    // Slice icon resource ID:
    0x69,
    0x00,
    0x00,
    0x00,
  };

  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&app_glance_with_slice_missing_subtitle,
                                          sizeof(app_glance_with_slice_missing_subtitle)),
                     0);

  AppGlance read_back_glance = {};
  pbl_test_assert_eq(app_glance_db_read_glance(&APP_GLANCE_TEST_UUID, &read_back_glance), 0);
  pbl_test_assert_eq(read_back_glance.num_slices, 1);
  pbl_test_assert_eq(read_back_glance.slices[0].icon_and_subtitle.icon_resource_id, 0x69);
  pbl_test_assert_str_eq(read_back_glance.slices[0].icon_and_subtitle.template_string, "");
}

// Glance Tests
////////////////////////////////////////////////////////////////

PBL_TEST(app_glance_db, basic_glance_insert_and_read) {
  const AppGlance glance = (AppGlance){
    .num_slices = 2,
    .slices = {
      {
        .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle =
            {
              .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_AIRPLANE,
              .template_string = "Test subtitle",
            },
      },
      {
        .expiration_time = 1465579430, // (Fri, 10 Jun 2016 17:23:50 GMT)
        .type = AppGlanceSliceType_IconAndSubtitle,
        .icon_and_subtitle = {
          .icon_resource_id = RESOURCE_ID_SETTINGS_ICON_BLUETOOTH,
          .template_string = "Test subtitle 2",
        },
      },
    },
  };
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &glance), 0);

  AppGlance read_back_glance = {};
  pbl_test_assert_eq(app_glance_db_read_glance(&APP_GLANCE_TEST_UUID, &read_back_glance), 0);
  pbl_test_assert_mem_eq(&glance, &read_back_glance, sizeof(AppGlance));
}

PBL_TEST(app_glance_db, reading_nonexistent_glance_returns_does_not_exist) {
  AppGlance glance = {};
  pbl_test_assert_eq(app_glance_db_read_glance(&UUID_INVALID, &glance), -ENOENT);
}

PBL_TEST(app_glance_db, reading_glance_with_invalid_arguments_fails) {
  // NULL UUID fails
  AppGlance glance_out = {};
  pbl_test_assert_eq(app_glance_db_read_glance(nullptr, &glance_out), -EINVAL);

  // NULL glance_out fails
  pbl_test_assert_eq(app_glance_db_read_glance(&APP_GLANCE_TEST_UUID, nullptr), -EINVAL);
}

PBL_TEST(app_glance_db, inserting_glance_with_invalid_arguments_fails) {
  // NULL UUID fails
  const AppGlance glance = {};
  pbl_test_assert_eq(app_glance_db_insert_glance(nullptr, &glance), -EINVAL);

  // NULL glance fails
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, nullptr), -EINVAL);

  // Glance with too many slices fails
  const AppGlance glance_with_too_many_slices = (AppGlance){
    .num_slices = 1337,
  };
  pbl_test_assert(glance_with_too_many_slices.num_slices > APP_GLANCE_DB_MAX_SLICES_PER_GLANCE);
  pbl_test_assert_eq(
      app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &glance_with_too_many_slices), -EINVAL);

  // Glance containing a slice with an invalid type fails
  const AppGlance glance_containing_slice_with_invalid_type = (AppGlance){
    .num_slices = 1,
    .slices = {
      {
        .expiration_time = 1464734484, // (Tue, 31 May 2016 22:41:24 GMT)
        .type = (AppGlanceSliceType)200,
      },
    },
  };
  pbl_test_assert(glance_containing_slice_with_invalid_type.slices[0].type >=
                  AppGlanceSliceTypeCount);
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID,
                                                 &glance_containing_slice_with_invalid_type),
                     -EINVAL);
}

PBL_TEST(app_glance_db, read_glance_creation_time) {
  time_t time_out;

  // Reading the creation time of a glance that doesn't exist should return "does not exist"
  pbl_test_assert_eq(app_glance_db_read_creation_time(&APP_GLANCE_TEST_UUID, &time_out), -ENOENT);

  // Insert a glance and check that the creation time we read back matches
  test_app_glance_db__basic_glance_blob_insert_and_read();
  pbl_test_assert_eq(app_glance_db_read_creation_time(&APP_GLANCE_TEST_UUID, &time_out), 0);
  pbl_test_assert_eq(time_out, 1464734484);
}

PBL_TEST(app_glance_db, read_glance_creation_time_with_invalid_arguments_fails) {
  // NULL UUID fails
  time_t time_out;
  pbl_test_assert_eq(app_glance_db_read_creation_time(nullptr, &time_out), -EINVAL);

  // NULL time_out fails
  pbl_test_assert_eq(app_glance_db_read_creation_time(&APP_GLANCE_TEST_UUID, nullptr), -EINVAL);
}

PBL_TEST(app_glance_db, empty_glance_insert_after_basic_glance_insert_succeeds) {
  // Call the basic glance insert test to insert the basic glance
  test_app_glance_db__basic_glance_insert_and_read();

  // Let some time pass so the creation time of this next glance insertion is newer
  pbl_realtime_set(pbl_realtime() + 10);

  // Try inserting an empty glance; this should succeed and clear the glance
  AppGlance empty_glance = {};
  pbl_test_assert_eq(app_glance_db_insert_glance(&APP_GLANCE_TEST_UUID, &empty_glance), 0);
  AppGlance read_back_glance = {};
  pbl_test_assert_eq(app_glance_db_read_glance(&APP_GLANCE_TEST_UUID, &read_back_glance), 0);
  pbl_test_assert_mem_eq(&empty_glance, &read_back_glance, sizeof(AppGlance));
}

PBL_TEST(app_glance_db, insert_no_app_installed) {
  s_app_install_id = INSTALL_ID_INVALID;
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          s_app_glance_basic, sizeof(s_app_glance_basic)),
                     -ENOENT);
}

PBL_TEST(app_glance_db, insert_app_not_in_cache) {
  s_app_install_id = 10;
  s_app_cache_entry_exists = false;
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          s_app_glance_basic, sizeof(s_app_glance_basic)),
                     0);

  pbl_test_assert_eq(s_fetch_count, 1);
  pbl_test_assert_eq(s_fetch_id, 10);
  pbl_test_assert(s_fetch_args == nullptr);
}

PBL_TEST(app_glance_db, insert_app_in_cache) {
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          s_app_glance_basic, sizeof(s_app_glance_basic)),
                     0);
  pbl_test_assert_eq(app_cache_app_launched_fake.call_count, 1);
}

// Creation times are 32 bits, placed relative to the current time, so ordering survives 2106
PBL_TEST(app_glance_db, creation_time_across_2106) {
  const time_t wrap = 1LL << 32;
  pbl_realtime_set(wrap + 1000);

  SerializedAppGlanceHeader before = {
    .version = APP_GLANCE_DB_CURRENT_VERSION,
    .creation_time = (uint32_t)(wrap - 100),
  };
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&before, sizeof(before)),
                     0);
  time_t time_out;
  pbl_test_assert_eq(app_glance_db_read_creation_time(&APP_GLANCE_TEST_UUID, &time_out), 0);
  pbl_test_assert(time_out == wrap - 100);

  SerializedAppGlanceHeader after = {
    .version = APP_GLANCE_DB_CURRENT_VERSION,
    .creation_time = (uint32_t)(wrap + 500),
  };
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&after, sizeof(after)),
                     0);
  pbl_test_assert_eq(app_glance_db_read_creation_time(&APP_GLANCE_TEST_UUID, &time_out), 0);
  pbl_test_assert(time_out == wrap + 500);

  // Older again
  pbl_test_assert_eq(app_glance_db_insert((uint8_t *)&APP_GLANCE_TEST_UUID, UUID_SIZE,
                                          (uint8_t *)&before, sizeof(before)),
                     -EINVAL);
}
