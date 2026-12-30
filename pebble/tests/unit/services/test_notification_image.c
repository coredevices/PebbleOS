/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/malloc.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/services/notifications/notification_image.h>

static const Uuid s_ids[] = {
  UuidMake(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1),
  UuidMake(2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2),
  UuidMake(3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3),
  UuidMake(4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4),
};

static int s_destroyed;

void imaging_image_destroy(GBitmap *bitmap) {
  if (bitmap) {
    s_destroyed++;
  }
  pbl_free(bitmap);
}

static const GBitmap *prv_show(const Uuid *id) {
  GBitmap *bitmap = pbl_zalloc(sizeof(*bitmap));
  uint8_t token;

  pbl_test_assert(notification_image_claim(id, &token));
  pbl_test_assert(notification_image_is_pending(id));
  pbl_test_assert(notification_image_store(token, bitmap));
  return bitmap;
}

static void prv_assert_image(const Uuid *id, const GBitmap *bitmap) {
  pbl_test_assert(notification_image_lock(id) == bitmap);
  notification_image_unlock();
}

PBL_TEST_SETUP(notification_image) {
  s_destroyed = 0;
}

PBL_TEST_TEARDOWN(notification_image) {
  notification_image_clear();
}

PBL_TEST(notification_image, image_of_the_claimed_item) {
  const GBitmap *first = prv_show(&s_ids[0]);
  uint8_t token;

  prv_assert_image(&s_ids[0], first);
  prv_assert_image(&s_ids[1], nullptr);
  pbl_test_assert(!notification_image_claim(&s_ids[0], &token));
}

PBL_TEST(notification_image, recent_image_needs_no_request) {
  const GBitmap *first = prv_show(&s_ids[0]);
  const GBitmap *second = prv_show(&s_ids[1]);
  uint8_t token;

  prv_assert_image(&s_ids[0], nullptr);

  pbl_test_assert(!notification_image_claim(&s_ids[0], &token));
  pbl_test_assert(!notification_image_is_pending(&s_ids[0]));
  prv_assert_image(&s_ids[0], first);

  pbl_test_assert(!notification_image_claim(&s_ids[1], &token));
  prv_assert_image(&s_ids[1], second);
  pbl_test_assert_eq(s_destroyed, 0);
}

PBL_TEST(notification_image, oldest_recent_image_is_dropped) {
  prv_show(&s_ids[0]);
  const GBitmap *second = prv_show(&s_ids[1]);
  prv_show(&s_ids[2]);
  prv_show(&s_ids[3]);
  uint8_t token;

  pbl_test_assert_eq(s_destroyed, 1);
  pbl_test_assert(!notification_image_claim(&s_ids[1], &token));
  prv_assert_image(&s_ids[1], second);

  pbl_test_assert(notification_image_claim(&s_ids[0], &token));
  pbl_test_assert(notification_image_is_pending(&s_ids[0]));
}

PBL_TEST(notification_image, response_after_a_recent_image_is_dropped) {
  GBitmap *late = pbl_zalloc(sizeof(*late));
  const GBitmap *first = prv_show(&s_ids[0]);
  uint8_t token;
  uint8_t unused;

  pbl_test_assert(notification_image_claim(&s_ids[1], &token));
  pbl_test_assert(!notification_image_claim(&s_ids[0], &unused));

  pbl_test_assert(!notification_image_store(token, late));
  pbl_test_assert_eq(s_destroyed, 1);
  prv_assert_image(&s_ids[0], first);
}

PBL_TEST(notification_image, clear_frees_every_image) {
  prv_show(&s_ids[0]);
  prv_show(&s_ids[1]);
  prv_show(&s_ids[2]);

  notification_image_clear();

  pbl_test_assert_eq(s_destroyed, 3);
  prv_assert_image(&s_ids[2], nullptr);
}
