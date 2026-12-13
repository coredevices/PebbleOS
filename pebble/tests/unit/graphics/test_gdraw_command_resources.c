/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h" // graphics tests utils

#include <string.h>

#include <fake_pbl_malloc.h>
#include <fake_resource_syscalls.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/gdraw_command.h>
#include <pebble/applib/graphics/gdraw_command_image.h>
#include <pebble/applib/graphics/gdraw_command_sequence.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/animation/gdraw_command_sequence.h>
#include <pebble/graphics/draw/gdraw_command_list.h>
#include <pebble/graphics/draw/gdraw_command_private.h>
#include <pebble/graphics/draw/gpath.h>
#include <pebble/graphics/draw/line.h>

// Stubs
void graphics_draw_circle(GContext *ctx, GPoint p, uint16_t radius) {
}
void graphics_fill_circle(GContext *ctx, GPoint p, uint16_t radius) {
}
void framebuffer_clear(FrameBuffer *f) {
}
void graphics_context_move_draw_box(GContext *ctx, GPoint offset) {
}
void graphics_line_draw_precise_stroked(GContext *ctx, GPointPrecise p0, GPointPrecise p1) {
}
const uint8_t *resource_get_builtin_bytes(ResAppNum app_num, uint32_t resource_id,
                                          uint32_t *num_bytes_out) {
  return nullptr;
}

void fake_applib_resource_set_try_max_bytes(size_t max_bytes);

PBL_TEST_TEARDOWN(gdraw_command_resources) {
  fake_applib_resource_set_try_max_bytes(SIZE_MAX);
}

PBL_TEST(gdraw_command_resources, load_pdci) {
  uint32_t resource_id = sys_resource_load_file_as_resource(TEST_IMAGES_PATH, TEST_PDC_FILE);
  pbl_test_assert(resource_id != UINT32_MAX);
  GDrawCommandImage *image = gdraw_command_image_create_with_resource(resource_id);
  pbl_test_assert(image != nullptr);
}

PBL_TEST(gdraw_command_resources, load_pdcs) {
  uint32_t resource_id = sys_resource_load_file_as_resource(TEST_IMAGES_PATH, TEST_PDC_FILE);
  pbl_test_assert(resource_id != UINT32_MAX);
  GDrawCommandSequence *sequence = gdraw_command_sequence_create_with_resource(resource_id);
  pbl_test_assert(sequence != nullptr);
}

// Without the memory for the whole animation, a system one is loaded as its last frame
PBL_TEST(gdraw_command_resources, load_pdcs_last_frame) {
  uint32_t resource_id = sys_resource_load_file_as_resource(
      TEST_IMAGES_PATH, "test_gdraw_command_resources__load_pdcs.pdc");
  pbl_test_assert(resource_id != UINT32_MAX);
  GDrawCommandSequence *full = gdraw_command_sequence_create_with_resource(resource_id);
  pbl_test_assert(full != nullptr);
  const uint16_t num_frames = gdraw_command_sequence_get_num_frames(full);
  pbl_test_assert(num_frames > 1);

  fake_applib_resource_set_try_max_bytes(0);
  GDrawCommandSequence *last = gdraw_command_sequence_create_with_resource(resource_id);
  pbl_test_assert(last != nullptr);
  pbl_test_assert_eq(gdraw_command_sequence_get_num_frames(last), 1);
  pbl_test_assert_eq(gdraw_command_sequence_get_play_count(last), 1);

  GDrawCommandFrame *expected = gdraw_command_sequence_get_frame_by_index(full, num_frames - 1);
  GDrawCommandFrame *actual = gdraw_command_sequence_get_frame_by_index(last, 0);
  const size_t frame_size = gdraw_command_frame_get_data_size(expected);
  pbl_test_assert_eq(gdraw_command_frame_get_data_size(actual), frame_size);
  pbl_test_assert(memcmp(expected, actual, frame_size) == 0);

  gdraw_command_sequence_destroy(last);
  gdraw_command_sequence_destroy(full);
}

// Test that loading an invalid PDC file fails
PBL_TEST(gdraw_command_resources, load_invalid) {
  uint32_t resource_id = sys_resource_load_file_as_resource(TEST_IMAGES_PATH, TEST_PDC_FILE);
  pbl_test_assert(resource_id != UINT32_MAX);

  // Test Command_Image
  GDrawCommandImage *image = gdraw_command_image_create_with_resource(resource_id);
  pbl_test_assert(image == nullptr);

  // Test Command Sequence
  GDrawCommandSequence *sequence = gdraw_command_sequence_create_with_resource(resource_id);
  pbl_test_assert(sequence == nullptr);
}
