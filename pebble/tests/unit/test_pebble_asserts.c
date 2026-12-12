/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/uuid.h>

#include <applib/graphics/graphics_circle.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble_asserts.h>

//! Welcome to the test file for all of our additional assertion macros.
//! You will find very basic tests, and only ones that pass (because a failure
//! would halt execution).
//!
//! You will also see that each test has a "local variable" and a "reference" section.
//! This is because it is very easy to make a macro that only works for variables and
//! and not references. This is the type of error the compiler will give if the macro
//! is built incorrectly.
//!
//! ../../tests/pebble/graphics/test_graphics_circle.c:181:3: error: cannot take the address of an
//! rvalue of type 'GRect' (aka 'struct GRect')
//! pbl_test_assert_grect_eq(GRect(-6, -6, 2, 2), grect_centered_internal(&p4, GSize(2, 2)));
//!
//! Please follow the guidelines and blend in with the other tests.

// Integer Comparisons
/////////////////////////

PBL_TEST(pebble_asserts, assert_cmp) {
  pbl_test_assert_gt(2, 1);

  pbl_test_assert_lt(1, 2);

  pbl_test_assert_le(1, 2);
  pbl_test_assert_le(1, 1);

  pbl_test_assert_ge(2, 1);
  pbl_test_assert_ge(1, 1);

  pbl_test_assert_ne(1, 2);
}

PBL_TEST(pebble_asserts, assert_within) {
  pbl_test_assert_within(0, 0, 0);
  pbl_test_assert_within(1, 1, 1);

  pbl_test_assert_within(1, 1, 10);
  pbl_test_assert_within(5, 1, 10);
  pbl_test_assert_within(10, 1, 10);

  pbl_test_assert_within(-10, -10, 0);
  pbl_test_assert_within(-5, -10, 0);
  pbl_test_assert_within(0, -10, 0);

  pbl_test_assert_within(0, -10, 0);
}

PBL_TEST(pebble_asserts, assert_near) {
  pbl_test_assert_near(0, 0, 0);
  pbl_test_assert_near(1, 1, 1);

  pbl_test_assert_near(1, 10, 10);
  pbl_test_assert_near(1, 5, 10);
  pbl_test_assert_near(0, 10, 10);
}

// GRect
/////////////////////////

#define EX_GRECT GRect(5, 6, 7, 8)

static GRect prv_get_grect(void) {
  return EX_GRECT;
}

PBL_TEST(pebble_asserts, equal_grect) {
  // test with local variable
  GRect a = EX_GRECT;
  GRect b = EX_GRECT;
  pbl_test_assert_grect_eq(a, b);

  // test with reference
  pbl_test_assert_grect_eq(prv_get_grect(), prv_get_grect());
}

// GPoint
/////////////////////////

#define EX_GPOINT GPoint(5, 6)

static GPoint prv_get_gpoint(void) {
  return EX_GPOINT;
}

PBL_TEST(pebble_asserts, equal_gpoint) {
  // test with local variable
  GPoint a = EX_GPOINT;
  GPoint b = EX_GPOINT;
  pbl_test_assert_gpoint_eq(a, b);

  // test with reference
  pbl_test_assert_gpoint_eq(prv_get_gpoint(), prv_get_gpoint());
}

// GSize
/////////////////////////

#define EX_GSIZE GSize(5, 6)

static GSize prv_get_gsize(void) {
  return EX_GSIZE;
}

PBL_TEST(pebble_asserts, equal_gsize) {
  // test with local variable
  GSize a = EX_GSIZE;
  GSize b = EX_GSIZE;
  pbl_test_assert_gsize_eq(a, b);

  // test with reference
  pbl_test_assert_gsize_eq(prv_get_gsize(), prv_get_gsize());
}

// Uuid
/////////////////////////

#define EX_UUID                                                                                    \
  ((Uuid){                                                                                         \
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff \
  })

static Uuid prv_get_uuid(void) {
  return EX_UUID;
}

PBL_TEST(pebble_asserts, equal_uuid) {
  // test with local variable
  Uuid a = EX_UUID;
  Uuid b = EX_UUID;
  pbl_test_assert_uuid_eq(a, b);

  // test with reference
  pbl_test_assert_uuid_eq(prv_get_uuid(), prv_get_uuid());
}

// EllipsisDrawConfig
/////////////////////////

#define EX_QDC                                        \
  ((EllipsisDrawConfig){                              \
    .start_quadrant = {.angle = 1000, .quadrant = 1}, \
    .full_quadrants = GCornersAll,                    \
    .end_quadrant = {                                 \
      .angle = 3000,                                  \
      .quadrant = 2,                                  \
    }                                                 \
  })

static EllipsisDrawConfig prv_get_edc(void) {
  return EX_QDC;
}

PBL_TEST(pebble_asserts, equal_qdc) {
  // test with local variable
  EllipsisDrawConfig a = EX_QDC;
  EllipsisDrawConfig b = EX_QDC;
  pbl_test_assert_edc_eq(a, b);

  // test with reference
  pbl_test_assert_edc_eq(prv_get_edc(), prv_get_edc());
}
