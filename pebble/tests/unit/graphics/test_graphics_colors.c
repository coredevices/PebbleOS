/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>

PBL_TEST(graphics_colors, black) {
  pbl_test_assert(GColorBlack.r == 0b00);
  pbl_test_assert(GColorBlack.g == 0b00);
  pbl_test_assert(GColorBlack.b == 0b00);
  pbl_test_assert(GColorBlack.a == 0b11);
}

PBL_TEST(graphics_colors, white) {
  pbl_test_assert(GColorWhite.r == 0b11);
  pbl_test_assert(GColorWhite.g == 0b11);
  pbl_test_assert(GColorWhite.b == 0b11);
  pbl_test_assert(GColorWhite.a == 0b11);
}

PBL_TEST(graphics_colors, red) {
  pbl_test_assert(GColorRed.r == 0b11);
  pbl_test_assert(GColorRed.g == 0b00);
  pbl_test_assert(GColorRed.b == 0b00);
  pbl_test_assert(GColorRed.a == 0b11);
}

PBL_TEST(graphics_colors, green) {
  pbl_test_assert(GColorGreen.r == 0b00);
  pbl_test_assert(GColorGreen.g == 0b11);
  pbl_test_assert(GColorGreen.b == 0b00);
  pbl_test_assert(GColorGreen.a == 0b11);
}

PBL_TEST(graphics_colors, blue) {
  pbl_test_assert(GColorBlue.r == 0b00);
  pbl_test_assert(GColorBlue.g == 0b00);
  pbl_test_assert(GColorBlue.b == 0b11);
  pbl_test_assert(GColorBlue.a == 0b11);
}

PBL_TEST(graphics_colors, equal) {
  pbl_test_assert(gcolor_equal(GColorBlue, GColorBlue));
  pbl_test_assert(gcolor_equal(GColorRed, GColorRed));
  pbl_test_assert(!gcolor_equal(GColorRed, GColorBlue));

  // Two colors with zero alpha values should be equal regardless of what their RGB channels are
  GColor8 color1 = GColorBlue;
  color1.a = 0;
  GColor8 color2 = GColorRed;
  color2.a = 0;
  pbl_test_assert(gcolor_equal(color1, color2));

  // But two colors with semi-transparent alpha values should not be equal if their RGB channels
  // don't match
  color1.a = 1;
  color2.a = 1;
  pbl_test_assert(!gcolor_equal(color1, color2));
}

PBL_TEST(graphics_colors, equal__deprecated) {
  pbl_test_assert(gcolor_equal__deprecated(GColorBlue, GColorBlue));
  pbl_test_assert(gcolor_equal__deprecated(GColorRed, GColorRed));
  pbl_test_assert(!gcolor_equal__deprecated(GColorRed, GColorBlue));

  // Check the behavior of the deprecated function (which is incorrect) that two colors with
  // zero alpha values but different RGB values are not considered equal
  GColor8 color1 = GColorBlue;
  color1.a = 0;
  GColor8 color2 = GColorRed;
  color2.a = 0;
  pbl_test_assert(!gcolor_equal__deprecated(color1, color2));
}

PBL_TEST(graphics_colors, inverted_readable_color) {
  GColor8 (*fun)(GColor8) = gcolor_legible_over;

  // transparent colors result in transparen - who has a better idea?
  pbl_test_assert_eq(GColorClearARGB8, fun(GColorClear).argb);

  //  // obvious cases
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorBlack).argb);
  pbl_test_assert_eq(GColorBlackARGB8, fun(GColorWhite).argb);

  //  // expectation as derived from Appfaces_all.psd
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0xff0000)).argb);
  pbl_test_assert_eq(GColorBlackARGB8, fun(GColorFromHEX(0x00aaff)).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0xaa0055)).argb);
  pbl_test_assert_eq(GColorBlackARGB8, fun(GColorFromHEX(0x55aa55)).argb);
  pbl_test_assert_eq(GColorBlackARGB8, fun(GColorFromHEX(0xff5555)).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0x0055aa)).argb);
  pbl_test_assert_eq(GColorBlackARGB8, fun(GColorFromHEX(0xff5500)).argb);
  pbl_test_assert_eq(GColorBlackARGB8, fun(GColorFromHEX(0xaaaaaa)).argb);

  //  // expectation as derived from Appfaces_generic_colors.psd
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0x0000aa)).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0x005500)).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0x550055)).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0xaa0000)).argb);

  // contradiction with previous case - oh dear...
  //  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0xff5500)).argb);

  pbl_test_assert_eq(GColorWhiteARGB8, fun(GColorFromHEX(0xaa5500)).argb);
}

PBL_TEST(graphics_colors, grayscale_colors) {
  pbl_test_assert_eq(GColorClearARGB8, gcolor_get_grayscale(GColorClear).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, gcolor_get_grayscale(GColorWhite).argb);
  pbl_test_assert_eq(GColorBlackARGB8, gcolor_get_grayscale(GColorBlack).argb);
  pbl_test_assert_eq(GColorLightGrayARGB8, gcolor_get_grayscale(GColorLightGray).argb);
  pbl_test_assert_eq(GColorDarkGrayARGB8, gcolor_get_grayscale(GColorDarkGray).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, gcolor_get_grayscale(GColorYellow).argb);
  pbl_test_assert_eq(GColorBlackARGB8, gcolor_get_grayscale(GColorBlue).argb);
  pbl_test_assert_eq(GColorLightGrayARGB8, gcolor_get_grayscale(GColorTiffanyBlue).argb);
  pbl_test_assert_eq(GColorDarkGrayARGB8, gcolor_get_grayscale(GColorOrange).argb);
}

PBL_TEST(graphics_colors, bw_colors) {
  pbl_test_assert_eq(GColorClearARGB8, gcolor_get_bw(GColorClear).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, gcolor_get_bw(GColorWhite).argb);
  pbl_test_assert_eq(GColorBlackARGB8, gcolor_get_bw(GColorBlack).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, gcolor_get_bw(GColorLightGray).argb);
  pbl_test_assert_eq(GColorBlackARGB8, gcolor_get_bw(GColorDarkGray).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, gcolor_get_bw(GColorYellow).argb);
  pbl_test_assert_eq(GColorBlackARGB8, gcolor_get_bw(GColorBlue).argb);
  pbl_test_assert_eq(GColorWhiteARGB8, gcolor_get_bw(GColorTiffanyBlue).argb);
  pbl_test_assert_eq(GColorBlackARGB8, gcolor_get_bw(GColorOrange).argb);
}

static void prv_test_get_luminance(GColor8 color_to_test, GColor8Component expected_luminance) {
  pbl_test_assert_eq(gcolor_get_luminance(color_to_test), expected_luminance);
  // Test that alpha doesn't affect luminance
  GColor8 semitransparent_color = color_to_test;
  semitransparent_color.a = 1;
  pbl_test_assert_eq(gcolor_get_luminance(semitransparent_color), expected_luminance);
  GColor8 transparent_color = color_to_test;
  transparent_color.a = 0;
  pbl_test_assert_eq(gcolor_get_luminance(transparent_color), expected_luminance);
}

PBL_TEST(graphics_colors, get_luminance) {
  prv_test_get_luminance(GColorBlack, 0);
  prv_test_get_luminance(GColorWhite, 3);
  prv_test_get_luminance(GColorYellow, 3);
  prv_test_get_luminance(GColorRed, 2);
  prv_test_get_luminance(GColorBlue, 1);
}

PBL_TEST(graphics_colors, tint_luminance_lookup_table_init) {
  GColor8 tint_color = GColorClear;
  GColor8 lookup_table_out[GCOLOR8_COMPONENT_NUM_VALUES];

  // Passing in NULL for lookup_table_out should assert
  pbl_test_assert_panic(gcolor_tint_luminance_lookup_table_init(tint_color, nullptr));

  // Setting the tint color to black should result in a gradient from black to white
  tint_color = GColorBlack;
  gcolor_tint_luminance_lookup_table_init(tint_color, lookup_table_out);
  pbl_test_assert(gcolor_equal(lookup_table_out[0], GColorBlack));
  pbl_test_assert(gcolor_equal(lookup_table_out[1], GColorDarkGray));
  pbl_test_assert(gcolor_equal(lookup_table_out[2], GColorLightGray));
  pbl_test_assert(gcolor_equal(lookup_table_out[3], GColorWhite));

  // Setting the tint color to blue should result in a gradient from blue to yellow
  tint_color = GColorBlue;
  gcolor_tint_luminance_lookup_table_init(tint_color, lookup_table_out);
  pbl_test_assert(gcolor_equal(lookup_table_out[0], GColorBlue));
  pbl_test_assert(gcolor_equal(lookup_table_out[1], GColorLiberty));
  pbl_test_assert(gcolor_equal(lookup_table_out[2], GColorBrass));
  pbl_test_assert(gcolor_equal(lookup_table_out[3], GColorYellow));

  // lookup_table_out's entries should all preserve the alpha of tint_color
  tint_color = GColorBlack;
  tint_color.a = 1;
  gcolor_tint_luminance_lookup_table_init(tint_color, lookup_table_out);
  for (GColor8Component i = 0; i < GCOLOR8_COMPONENT_NUM_VALUES; i++) {
    pbl_test_assert_eq(lookup_table_out[i].a, tint_color.a);
  }
}

static void prv_test_tint_using_luminance_and_perform_lookup_using_color_luminance(
    GColor8 src_color, GColor8 tint_color, GColor8 expected_result_color) {
  GColor8 lookup_table[GCOLOR8_COMPONENT_NUM_VALUES];
  gcolor_tint_luminance_lookup_table_init(tint_color, lookup_table);
  pbl_test_assert(gcolor_equal(
      gcolor_perform_lookup_using_color_luminance_and_multiply_alpha(src_color, lookup_table),
      expected_result_color));
  pbl_test_assert(
      gcolor_equal(gcolor_tint_using_luminance_and_multiply_alpha(src_color, tint_color),
                   expected_result_color));
}

PBL_TEST(graphics_colors, tint_using_luminance_and_perform_lookup_using_color_luminance) {
  // Passing in NULL for lookup_table should assert
  pbl_test_assert_panic(
      gcolor_perform_lookup_using_color_luminance_and_multiply_alpha(GColorRed, nullptr));

  // A src_color of yellow should have a luminance that picks white from lookup_table
  // initialized with a tint_color of black
  prv_test_tint_using_luminance_and_perform_lookup_using_color_luminance(GColorYellow, GColorBlack,
                                                                         GColorWhite);

  // A src_color of red should have a luminance that picks light gray from lookup_table initialized
  // with a tint_color of black
  prv_test_tint_using_luminance_and_perform_lookup_using_color_luminance(GColorRed, GColorBlack,
                                                                         GColorLightGray);

  // A src_color of blue should have a luminance that picks dark gray from lookup_table
  // initialized with a tint_color of black
  prv_test_tint_using_luminance_and_perform_lookup_using_color_luminance(GColorBlue, GColorBlack,
                                                                         GColorDarkGray);

  // A src_color of black should have a luminance that picks black from lookup_table initialized
  // with a tint_color of black
  prv_test_tint_using_luminance_and_perform_lookup_using_color_luminance(GColorBlack, GColorBlack,
                                                                         GColorBlack);
}

PBL_TEST(graphics_colors, component_multiply) {
  const GColor8Component max_component_value = GCOLOR8_COMPONENT_NUM_VALUES - 1;

  // 0% multiplied by anything is 0%
  for (GColor8Component i = 0; i <= max_component_value; i++) {
    pbl_test_assert_eq(gcolor_component_multiply(i, 0), 0);
    pbl_test_assert_eq(gcolor_component_multiply(0, i), 0);
  }

  // Associative property (excluding 0% since we already test it above)
  for (GColor8Component i = 1; i <= max_component_value; i++) {
    for (GColor8Component j = 1; j <= max_component_value; j++) {
      pbl_test_assert_eq(gcolor_component_multiply(i, j), gcolor_component_multiply(j, i));
    }
  }

  // A few specific combinations
  pbl_test_assert_eq(gcolor_component_multiply(3, 3), 3);
  pbl_test_assert_eq(gcolor_component_multiply(3, 2), 2);
  pbl_test_assert_eq(gcolor_component_multiply(2, 2), 1);
  pbl_test_assert_eq(gcolor_component_multiply(1, 3), 1);
  pbl_test_assert_eq(gcolor_component_multiply(2, 1), 1);
}
