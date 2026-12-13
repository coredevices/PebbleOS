/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>

#include <pbl/logging/logging.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/applib/graphics/gdraw_command.h>
#include <pebble/applib/graphics/gdraw_command_sequence.h>
#include <pebble/graphics/draw/gdraw_command_private.h>
#include <pebble/syscall/syscall.h>

static bool prv_load(uint32_t resource_id, size_t offset, void *data, size_t size,
                     size_t data_size) {
  return (offset + size <= data_size) &&
         (sys_resource_load_range(SYSTEM_APP, resource_id, PDCS_DATA_OFFSET + offset, data, size) ==
          size);
}

static GDrawCommandSequence *prv_create_last_frame(uint32_t resource_id, size_t data_size) {
  GDrawCommandSequence header;
  if (!prv_load(resource_id, 0, &header, sizeof(header), data_size) || header.num_frames == 0) {
    return nullptr;
  }

  size_t offset = sizeof(header);
  size_t frame_offset = offset;
  for (uint16_t i = 0; i < header.num_frames; i++) {
    GDrawCommandFrame frame;
    frame_offset = offset;
    if (!prv_load(resource_id, offset, &frame, sizeof(frame), data_size)) {
      return nullptr;
    }
    offset += sizeof(frame);

    for (uint16_t j = 0; j < frame.command_list.num_commands; j++) {
      GDrawCommand command;
      if (!prv_load(resource_id, offset, &command, sizeof(command), data_size)) {
        return nullptr;
      }
      offset += sizeof(command) + command.num_points * sizeof(GPoint);
    }
  }

  if (offset != data_size) {
    return nullptr;
  }

  const size_t frame_size = offset - frame_offset;
  const size_t size = sizeof(header) + frame_size;
  GDrawCommandSequence *sequence = applib_malloc_try(size);
  if (!sequence) {
    return nullptr;
  }

  *sequence = header;
  sequence->play_count = 1;
  sequence->num_frames = 1;
  if (!prv_load(resource_id, frame_offset, sequence->frames, frame_size, data_size) ||
      !gdraw_command_sequence_validate(sequence, size)) {
    applib_free(sequence);
    return nullptr;
  }

  return sequence;
}

GDrawCommandSequence *gdraw_command_sequence_create_with_resource(uint32_t resource_id) {
  ResAppNum app_num = sys_get_current_resource_num();
  return gdraw_command_sequence_create_with_resource_system(app_num, resource_id);
}

GDrawCommandSequence *gdraw_command_sequence_create_with_resource_system(ResAppNum app_num,
                                                                         uint32_t resource_id) {
  uint32_t data_size;
  if (!gdraw_command_resource_is_valid(app_num, resource_id, PDCS_SIGNATURE, &data_size)) {
    return nullptr;
  }

  // System animations fall back to their last frame when the heap has no room for them
  GDrawCommandSequence *draw_command_sequence =
      (app_num == SYSTEM_APP)
          ? applib_resource_mmap_or_load_try(app_num, resource_id, PDCS_DATA_OFFSET, data_size,
                                             false)
          : applib_resource_mmap_or_load(app_num, resource_id, PDCS_DATA_OFFSET, data_size, false);
  if (!draw_command_sequence && (app_num == SYSTEM_APP)) {
    PBL_LOG_WRN("No memory for animation %" PRIu32 ", showing its last frame", resource_id);
    return prv_create_last_frame(resource_id, data_size);
  }

  if (!gdraw_command_sequence_validate(draw_command_sequence, data_size)) {
    gdraw_command_sequence_destroy(draw_command_sequence);
    return nullptr;
  }

  return draw_command_sequence;
}
