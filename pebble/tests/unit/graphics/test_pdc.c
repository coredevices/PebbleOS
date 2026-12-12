/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>

//// Stubs

// tests
PBL_TEST(pdc, draw_pdc_image) {
  GBitmap *bitmap = setup_pbi_test(TEST_PDC_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}
