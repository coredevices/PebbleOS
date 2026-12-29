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

void fake_applib_resource_set_max_bytes(size_t max_bytes);
void fake_applib_resource_set_try_max_bytes(size_t max_bytes);

PBL_TEST_TEARDOWN(gdraw_command_resources) {
  fake_applib_resource_set_max_bytes(SIZE_MAX);
  fake_applib_resource_set_try_max_bytes(SIZE_MAX);
}

#define THIRD_PARTY_APP ((ResAppNum)1)

// A resource of the given signature whose header claims more data than it holds
static uint32_t prv_create_oversized_resource(const char *signature) {
  uint8_t resource[58] = {};
  memcpy(resource, signature, 4);
  memset(&resource[PDCI_SIZE_OFFSET], 0xf0, sizeof(uint32_t));

  const uint32_t resource_id = sys_resource_load_bytes_as_resource(resource, sizeof(resource));
  pbl_test_assert(resource_id != UINT32_MAX);
  return resource_id;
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

// The size a PDC claims is not allocated when the resource is shorter than that
PBL_TEST(gdraw_command_resources, load_oversized_data_size) {
  fake_applib_resource_set_max_bytes(64 * 1024);
  fake_applib_resource_set_try_max_bytes(64 * 1024);

  uint32_t resource_id = prv_create_oversized_resource("PDCI");
  pbl_test_assert(gdraw_command_image_create_with_resource_system(THIRD_PARTY_APP, resource_id) ==
                  nullptr);

  resource_id = prv_create_oversized_resource("PDCS");
  pbl_test_assert(
      gdraw_command_sequence_create_with_resource_system(THIRD_PARTY_APP, resource_id) == nullptr);
}

// Another app's PDC is loaded, but running out of memory for it is not fatal
PBL_TEST(gdraw_command_resources, load_third_party_without_memory) {
  uint32_t pdci_id = sys_resource_load_file_as_resource(
      TEST_IMAGES_PATH, "test_gdraw_command_resources__load_pdci.pdc");
  uint32_t pdcs_id = sys_resource_load_file_as_resource(
      TEST_IMAGES_PATH, "test_gdraw_command_resources__load_pdcs.pdc");
  pbl_test_assert((pdci_id != UINT32_MAX) && (pdcs_id != UINT32_MAX));

  GDrawCommandImage *image =
      gdraw_command_image_create_with_resource_system(THIRD_PARTY_APP, pdci_id);
  pbl_test_assert(image != nullptr);
  gdraw_command_image_destroy(image);
  GDrawCommandSequence *sequence =
      gdraw_command_sequence_create_with_resource_system(THIRD_PARTY_APP, pdcs_id);
  pbl_test_assert(sequence != nullptr);
  gdraw_command_sequence_destroy(sequence);

  fake_applib_resource_set_max_bytes(0);
  fake_applib_resource_set_try_max_bytes(0);
  pbl_test_assert(gdraw_command_image_create_with_resource_system(THIRD_PARTY_APP, pdci_id) ==
                  nullptr);
  pbl_test_assert(gdraw_command_sequence_create_with_resource_system(THIRD_PARTY_APP, pdcs_id) ==
                  nullptr);
}
