/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/notif_db.h>
#include <pebble/services/notifications/notification_storage.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_kernel_services_notifications.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////////////////////////////////

static bool s_dismissal_sync;

bool alerts_preferences_get_notification_dismissal_sync(void) {
  return s_dismissal_sync;
}

PBL_TEST_SETUP(notif_db) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  notification_storage_reset();
  fake_kernel_services_notifications_reset();
  s_dismissal_sync = false;
}

PBL_TEST_TEARDOWN(notif_db) {
}

PBL_TEST(notif_db, get_length) {
  SerializedTimelineItemHeader hdr = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr.common.id);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr, UUID_SIZE), sizeof(hdr));
}

PBL_TEST(notif_db, insert_remove) {
  SerializedTimelineItemHeader hdr = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr.common.id);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_delete((uint8_t *)&hdr, UUID_SIZE), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr, UUID_SIZE), 0);
}

PBL_TEST(notif_db, flush) {
  SerializedTimelineItemHeader hdr1 = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr1.common.id);
  SerializedTimelineItemHeader hdr2 = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr2.common.id);
  SerializedTimelineItemHeader hdr3 = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr3.common.id);

  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr1, UUID_SIZE, (uint8_t *)&hdr1, sizeof(hdr1)),
                     0);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr2, UUID_SIZE, (uint8_t *)&hdr2, sizeof(hdr2)),
                     0);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr3, UUID_SIZE, (uint8_t *)&hdr3, sizeof(hdr3)),
                     0);
  pbl_test_assert_eq(notif_db_flush(), 0);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr1, UUID_SIZE), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr2, UUID_SIZE), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr3, UUID_SIZE), 0);
}

PBL_TEST(notif_db, redelivery_after_dismissal) {
  s_dismissal_sync = true;
  SerializedTimelineItemHeader hdr = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr.common.id);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_delete((uint8_t *)&hdr, UUID_SIZE), 0);

  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr, UUID_SIZE), 0);
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 0);
  pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), 0);

  hdr.common.status = TimelineItemStatusRead;
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr, UUID_SIZE), 0);
  pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), 0);
}

PBL_TEST(notif_db, redelivery_updates_status) {
  SerializedTimelineItemHeader hdr = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr.common.id);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);

  hdr.common.status = TimelineItemStatusRead;
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr, UUID_SIZE), sizeof(hdr));
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), 1);

  uint8_t status;
  pbl_test_assert(notification_storage_get_status(&hdr.common.id, &status));
  pbl_test_assert_eq(status, TimelineItemStatusRead);
}

PBL_TEST(notif_db, redelivery_after_dismissal_without_sync) {
  SerializedTimelineItemHeader hdr = {
    .common = {
      .ancs_uid = 1,
      .layout = 0,
      .flags = 0,
      .timestamp = 0,
    },
  };
  uuid_generate(&hdr.common.id);
  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_delete((uint8_t *)&hdr, UUID_SIZE), 0);

  pbl_test_assert_eq(notif_db_insert((uint8_t *)&hdr, UUID_SIZE, (uint8_t *)&hdr, sizeof(hdr)), 0);
  pbl_test_assert_eq(notif_db_get_len((uint8_t *)&hdr, UUID_SIZE), sizeof(hdr));
  pbl_test_assert_eq(fake_kernel_services_notifications_ancs_notifications_count(), 1);
  pbl_test_assert_eq(fake_kernel_services_notifications_acted_upon_count(), 0);
}
