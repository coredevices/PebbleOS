/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/graphics/draw/raw_image.h>
#include <pebble/graphics/ui/kino/kino_reel.h>
#include <pebble/graphics/ui/kino/kino_reel_custom.h>
#include <pebble/graphics/ui/kino/kino_reel_pdci.h>
#include <subsys/graphics/ui/kino/kino_reel_gbitmap.h>
#include <subsys/graphics/ui/kino/kino_reel_gbitmap_sequence.h>
#include <subsys/graphics/ui/kino/kino_reel_pdcs.h>

// Fakes
////////////////////////////////////
#include <fake_resource_syscalls.h>

// Stubs
////////////////////////////////////

void framebuffer_clear(FrameBuffer *f) {
}
void graphics_context_move_draw_box(GContext *ctx, GPoint offset) {
}
typedef uint16_t ResourceId;
const uint8_t *resource_get_builtin_bytes(ResAppNum app_num, uint32_t resource_id,
                                          uint32_t *num_bytes_out) {
  return nullptr;
}

// Helper Functions
////////////////////////////////////
#include "../graphics/8bit/test_framebuffer.h"
#include "../graphics/test_graphics.h"

static FrameBuffer *fb = nullptr;

// Setup
PBL_TEST_SETUP(kino_reel) {
  fb = malloc(sizeof(FrameBuffer));
  fb->size = (GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT};
}

// Teardown
PBL_TEST_TEARDOWN(kino_reel) {
  free(fb);
}

// Tests
////////////////////////////////////

PBL_TEST(kino_reel, resource_gbitmap) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // Test loading GBitmap Kino Reel
  uint32_t resource_id =
      sys_resource_load_file_as_resource(TEST_IMAGES_PATH, "test_kino_reel__resource_gbitmap.pbi");
  pbl_test_assert(resource_id != UINT32_MAX);

  KinoReel *kino_reel = kino_reel_create_with_resource(resource_id);
  pbl_test_assert(kino_reel);
  pbl_test_assert(kino_reel_get_type(kino_reel) == KinoReelTypeGBitmap);
  pbl_test_assert_eq(kino_reel_get_data_size(kino_reel), 2308);

  kino_reel_draw(kino_reel, &ctx, GPointZero);
}

PBL_TEST(kino_reel, resource_gbitmap_sequence) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // Test loading GBitmap Sequence Kino Reel
  uint32_t resource_id = sys_resource_load_file_as_resource(
      TEST_IMAGES_PATH, "test_kino_reel__resource_gbitmap_sequence.apng");
  pbl_test_assert(resource_id != UINT32_MAX);

  KinoReel *kino_reel = kino_reel_create_with_resource(resource_id);
  pbl_test_assert(kino_reel);
  pbl_test_assert(kino_reel_get_type(kino_reel) == KinoReelTypeGBitmapSequence);
  // We expect the default 0 because get_data_size hasn't been implemented for GBitmapSequence
  pbl_test_assert_eq(kino_reel_get_data_size(kino_reel), 0);

  kino_reel_draw(kino_reel, &ctx, GPointZero);
}

PBL_TEST(kino_reel, resource_pdci) {
  // Test loading PDCI Kino Reel
  uint32_t resource_id =
      sys_resource_load_file_as_resource(TEST_IMAGES_PATH, "test_kino_reel__resource_pdci.pdc");
  pbl_test_assert(resource_id != UINT32_MAX);

  KinoReel *kino_reel = kino_reel_create_with_resource(resource_id);
  pbl_test_assert(kino_reel);
  pbl_test_assert(kino_reel_get_type(kino_reel) == KinoReelTypePDCI);
  pbl_test_assert_eq(kino_reel_get_data_size(kino_reel), 192);
}

PBL_TEST(kino_reel, resource_pdcs) {
  // Test loading PDCS Kino Reel
  uint32_t resource_id =
      sys_resource_load_file_as_resource(TEST_IMAGES_PATH, "test_kino_reel__resource_pdcs.pdc");
  pbl_test_assert(resource_id != UINT32_MAX);

  KinoReel *kino_reel = kino_reel_create_with_resource(resource_id);
  pbl_test_assert(kino_reel);
  pbl_test_assert(kino_reel_get_type(kino_reel) == KinoReelTypePDCS);
  pbl_test_assert_eq(kino_reel_get_data_size(kino_reel), 356);
}

PBL_TEST(kino_reel, verify_pdci_get_list) {
  // Test loading PDCI Kino Reel
  uint32_t resource_id =
      sys_resource_load_file_as_resource(TEST_IMAGES_PATH, "test_kino_reel__resource_pdci.pdc");
  pbl_test_assert(resource_id != UINT32_MAX);

  KinoReel *kino_reel = kino_reel_create_with_resource(resource_id);
  pbl_test_assert(kino_reel);
  pbl_test_assert(kino_reel_get_type(kino_reel) == KinoReelTypePDCI);

  // Verify that list retrieved from kino_reel same as from command_image
  GDrawCommandList *list = kino_reel_get_gdraw_command_list(kino_reel);
  GDrawCommandList *list_direct =
      gdraw_command_image_get_command_list(kino_reel_get_gdraw_command_image(kino_reel));
  pbl_test_assert(list == list_direct && list != nullptr);
}

PBL_TEST(kino_reel, verify_pdcs_get_list) {
  // Test loading PDCI Kino Reel
  uint32_t resource_id =
      sys_resource_load_file_as_resource(TEST_IMAGES_PATH, "test_kino_reel__resource_pdcs.pdc");
  pbl_test_assert(resource_id != UINT32_MAX);

  KinoReel *kino_reel = kino_reel_create_with_resource(resource_id);
  pbl_test_assert(kino_reel);
  pbl_test_assert(kino_reel_get_type(kino_reel) == KinoReelTypePDCS);

  kino_reel_set_elapsed(kino_reel, 0);
  GDrawCommandList *list1 = kino_reel_get_gdraw_command_list(kino_reel);
  GDrawCommandList *list1_direct =
      gdraw_command_frame_get_command_list(gdraw_command_sequence_get_frame_by_elapsed(
          kino_reel_get_gdraw_command_sequence(kino_reel), 0));
  pbl_test_assert(list1 != nullptr);
  pbl_test_assert(list1 == list1_direct);

  // Test that after elapsed, frame has changed and new list is correct
  kino_reel_set_elapsed(kino_reel, 100);
  GDrawCommandList *list2 = kino_reel_get_gdraw_command_list(kino_reel);
  GDrawCommandList *list2_direct =
      gdraw_command_frame_get_command_list(gdraw_command_sequence_get_frame_by_elapsed(
          kino_reel_get_gdraw_command_sequence(kino_reel), 100));
  pbl_test_assert(list2 != nullptr);
  pbl_test_assert(list2 != list1);
  pbl_test_assert(list2 == list2_direct);
}

static KinoReelProcessor s_dummy_processor;

static void prv_dummy_impl_draw_processed(KinoReel *reel, GContext *ctx, GPoint offset,
                                          KinoReelProcessor *processor) {
  pbl_test_assert_ptr_eq(processor, &s_dummy_processor);
}

PBL_TEST(kino_reel, draw_processed) {
  // Calling kino_reel_draw_processed() should pass the processor to the .draw_processed function
  const KinoReelImpl dummy_impl = (KinoReelImpl){
    .draw_processed = prv_dummy_impl_draw_processed,
  };
  KinoReel *kino_reel = kino_reel_custom_create(&dummy_impl, nullptr);
  GContext ctx;
  kino_reel_draw_processed(kino_reel, &ctx, GPointZero, &s_dummy_processor);
}
