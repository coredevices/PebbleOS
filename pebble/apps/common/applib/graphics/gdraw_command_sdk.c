/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/byteorder.h>

#include <pebble/applib/applib_resource_private.h>
#include <pebble/applib/graphics/gdraw_command.h>
#include <pebble/applib/graphics/gdraw_command_image.h>
#include <pebble/graphics/draw/gdraw_command_private.h>
#include <pebble/syscalls.h>

bool gdraw_command_resource_is_valid(ResAppNum app_num, uint32_t resource_id,
                                     uint32_t expected_signature, uint32_t *data_size) {
  // Load file signature, and check that it matches the expected_signature
  uint32_t data_signature;
  if (!(sys_resource_load_range(app_num, resource_id, 0, (uint8_t *)&data_signature,
                                sizeof(data_signature)) == sizeof(data_signature) &&
        (pbl_be32_to_cpu(data_signature) == expected_signature))) {
    return false;
  }

  // Data is the second entry after the resource signature
  if (data_size) {
    uint32_t output_data_size;
    static_assert(PDCI_SIZE_OFFSET == PDCS_SIZE_OFFSET,
                  "code re-use between PDCI/PDCS requires same file format header");

    if (sys_resource_load_range(app_num, resource_id, sizeof(expected_signature),
                                (uint8_t *)&output_data_size,
                                sizeof(output_data_size)) != sizeof(output_data_size)) {
      return false;
    }
    // The data cannot be longer than what follows the header in the resource
    const size_t size = sys_resource_size(app_num, resource_id);
    if ((size < PDCI_DATA_OFFSET) || (output_data_size > size - PDCI_DATA_OFFSET)) {
      return false;
    }
    *data_size = output_data_size;
  }
  return true;
}

GDrawCommandImage *gdraw_command_image_create_with_resource(uint32_t resource_id) {
  ResAppNum app_num = sys_get_current_resource_num();

  return gdraw_command_image_create_with_resource_system(app_num, resource_id);
}

GDrawCommandImage *gdraw_command_image_create_with_resource_system(ResAppNum app_num,
                                                                   uint32_t resource_id) {
  uint32_t data_size;
  if (!gdraw_command_resource_is_valid(app_num, resource_id, PDCI_SIGNATURE, &data_size)) {
    return nullptr;
  }

  // Another app's image is not loaded when the heap has no room for it
  GDrawCommandImage *draw_command_image =
      (app_num == SYSTEM_APP)
          ? applib_resource_mmap_or_load(app_num, resource_id, PDCI_DATA_OFFSET, data_size, false)
          : applib_resource_mmap_or_load_try(app_num, resource_id, PDCI_DATA_OFFSET, data_size,
                                             false);

  // Validate the loaded command image
  if (!gdraw_command_image_validate(draw_command_image, data_size)) {
    gdraw_command_image_destroy(draw_command_image);
    return nullptr;
  }

  return draw_command_image;
}
