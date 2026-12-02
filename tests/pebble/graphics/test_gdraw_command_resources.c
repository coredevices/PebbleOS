/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h" // graphics tests utils

#include <string.h>

#include <applib/graphics/gdraw_command.h>
#include <applib/graphics/gdraw_command_image.h>
#include <applib/graphics/gdraw_command_list.h>
#include <applib/graphics/gdraw_command_private.h>
#include <applib/graphics/gpath.h>
#include <applib/graphics/graphics.h>
#include <applib/graphics/graphics_line.h>
#include <applib/graphics/gtypes.h>
#include <clar.h>
#include <fake_pbl_malloc.h>
#include <fake_resource_syscalls.h>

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

void test_gdraw_command_resources__cleanup(void) {
  fake_applib_resource_set_try_max_bytes(SIZE_MAX);
}

void test_gdraw_command_resources__load_pdci(void) {
  uint32_t resource_id = sys_resource_load_file_as_resource(TEST_IMAGES_PATH, TEST_PDC_FILE);
  cl_assert(resource_id != UINT32_MAX);
  GDrawCommandImage *image = gdraw_command_image_create_with_resource(resource_id);
  cl_assert(image != nullptr);
}

void test_gdraw_command_resources__load_pdcs(void) {
  uint32_t resource_id = sys_resource_load_file_as_resource(TEST_IMAGES_PATH, TEST_PDC_FILE);
  cl_assert(resource_id != UINT32_MAX);
  GDrawCommandSequence *sequence = gdraw_command_sequence_create_with_resource(resource_id);
  cl_assert(sequence != nullptr);
}

// Without the memory for the whole animation, a system one is loaded as its last frame
void test_gdraw_command_resources__load_pdcs_last_frame(void) {
  uint32_t resource_id = sys_resource_load_file_as_resource(
      TEST_IMAGES_PATH, "test_gdraw_command_resources__load_pdcs.pdc");
  cl_assert(resource_id != UINT32_MAX);
  GDrawCommandSequence *full = gdraw_command_sequence_create_with_resource(resource_id);
  cl_assert(full != nullptr);
  const uint16_t num_frames = gdraw_command_sequence_get_num_frames(full);
  cl_assert(num_frames > 1);

  fake_applib_resource_set_try_max_bytes(0);
  GDrawCommandSequence *last = gdraw_command_sequence_create_with_resource(resource_id);
  cl_assert(last != nullptr);
  cl_assert_equal_i(gdraw_command_sequence_get_num_frames(last), 1);
  cl_assert_equal_i(gdraw_command_sequence_get_play_count(last), 1);

  GDrawCommandFrame *expected = gdraw_command_sequence_get_frame_by_index(full, num_frames - 1);
  GDrawCommandFrame *actual = gdraw_command_sequence_get_frame_by_index(last, 0);
  const size_t frame_size = gdraw_command_frame_get_data_size(expected);
  cl_assert_equal_i(gdraw_command_frame_get_data_size(actual), frame_size);
  cl_assert(memcmp(expected, actual, frame_size) == 0);

  gdraw_command_sequence_destroy(last);
  gdraw_command_sequence_destroy(full);
}

// Test that loading an invalid PDC file fails
void test_gdraw_command_resources__load_invalid(void) {
  uint32_t resource_id = sys_resource_load_file_as_resource(TEST_IMAGES_PATH, TEST_PDC_FILE);
  cl_assert(resource_id != UINT32_MAX);

  // Test Command_Image
  GDrawCommandImage *image = gdraw_command_image_create_with_resource(resource_id);
  cl_assert(image == nullptr);

  // Test Command Sequence
  GDrawCommandSequence *sequence = gdraw_command_sequence_create_with_resource(resource_id);
  cl_assert(sequence == nullptr);
}
