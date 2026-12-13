/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/applib/graphics/gdraw_command.h>
#include <pebble/graphics/animation/gdraw_command_sequence.h>
#include <pebble/graphics/draw/gdraw_command_private.h>
#include <pebble/syscall/syscall.h>

#define GDRAW_COMMAND_SEQUENCE_PLAY_COUNT_INFINITE_STORED ((uint16_t)~0)

static GDrawCommandFrame *prv_next_frame(GDrawCommandFrame *frame) {
  // Iterate to the end of the command list (next frame starts immediately afterwards)
  return gdraw_command_list_iterate_private(&frame->command_list, nullptr, nullptr);
}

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

GDrawCommandSequence *gdraw_command_sequence_clone(GDrawCommandSequence *sequence) {
  if (!sequence) {
    return nullptr;
  }

  // potentially extracting into a generic task_ptrdup(void *, size_t)
  size_t size = gdraw_command_sequence_get_data_size(sequence);
  GDrawCommandSequence *result = applib_malloc(size);
  if (result) {
    memcpy(result, sequence, size);
  }

  return result;
}

void gdraw_command_sequence_destroy(GDrawCommandSequence *sequence) {
  applib_resource_munmap_or_free(sequence);
}

bool gdraw_command_sequence_validate(GDrawCommandSequence *sequence, size_t size) {
  if (!sequence || (size < sizeof(GDrawCommandSequence)) ||
      (sequence->version > GDRAW_COMMAND_VERSION) || (sequence->num_frames == 0)) {
    return false;
  }

  uint8_t *end = (uint8_t *)sequence + size;
  GDrawCommandFrame *frame = sequence->frames;
  for (uint32_t i = 0; i < sequence->num_frames; i++) {
    if (((uint8_t *)frame >= end) ||
        !gdraw_command_frame_validate(frame, (size_t)(end - (uint8_t *)frame))) {
      return false;
    }
    frame = prv_next_frame(frame);
  }

  return (end == (uint8_t *)frame);
}

static uint32_t prv_get_single_play_duration(GDrawCommandSequence *sequence) {
  uint32_t total = 0;
  GDrawCommandFrame *frame = sequence->frames;
  for (uint32_t i = 0; i < sequence->num_frames; i++) {
    total += gdraw_command_frame_get_duration(frame);
    frame = prv_next_frame(frame);
  }
  return total;
}

GDrawCommandFrame *gdraw_command_sequence_get_frame_by_elapsed(GDrawCommandSequence *sequence,
                                                               uint32_t elapsed) {
  if (!sequence) {
    return nullptr;
  }

  if ((sequence->play_count != GDRAW_COMMAND_SEQUENCE_PLAY_COUNT_INFINITE_STORED) &&
      (elapsed >= gdraw_command_sequence_get_total_duration(sequence))) {
    // return the last frame if the elapsed time is longer than the total duration
    return gdraw_command_sequence_get_frame_by_index(sequence, sequence->num_frames - 1);
  }

  elapsed %= prv_get_single_play_duration(sequence);

  uint32_t total = 0;
  GDrawCommandFrame *frame = sequence->frames;
  for (uint32_t i = 0; i < sequence->num_frames; i++) {
    total += gdraw_command_frame_get_duration(frame);

    if (total > elapsed) {
      break;
    }

    frame = prv_next_frame(frame);
  }
  // return the last frame in the sequence if the elapsed time is longer than the total time of the
  // sequence
  return frame;
}

GDrawCommandFrame *gdraw_command_sequence_get_frame_by_index(GDrawCommandSequence *sequence,
                                                             uint32_t index) {
  if (!sequence || (index >= sequence->num_frames)) {
    return nullptr;
  }

  GDrawCommandFrame *frame = sequence->frames;
  for (uint32_t i = 0; i < index; i++) {
    frame = prv_next_frame(frame);
  }
  return frame;
}

size_t gdraw_command_sequence_get_data_size(GDrawCommandSequence *sequence) {
  if (!sequence) {
    return 0;
  }

  size_t size = sizeof(GDrawCommandSequence);
  GDrawCommandFrame *frame = sequence->frames;
  for (uint32_t i = 0; i < sequence->num_frames; i++) {
    size += gdraw_command_frame_get_data_size(frame);
    frame = prv_next_frame(frame);
  }

  return size;
}

GSize gdraw_command_sequence_get_bounds_size(GDrawCommandSequence *sequence) {
  if (!sequence) {
    return GSizeZero;
  }

  return sequence->size;
}

void gdraw_command_sequence_set_bounds_size(GDrawCommandSequence *sequence, GSize size) {
  if (!sequence) {
    return;
  }

  sequence->size = size;
}

uint32_t gdraw_command_sequence_get_play_count(GDrawCommandSequence *sequence) {
  if (!sequence) {
    return 0;
  }

  if (sequence->play_count == GDRAW_COMMAND_SEQUENCE_PLAY_COUNT_INFINITE_STORED) {
    return PLAY_COUNT_INFINITE;
  }
  return sequence->play_count;
}

void gdraw_command_sequence_set_play_count(GDrawCommandSequence *sequence, uint32_t play_count) {
  if (!sequence) {
    return;
  }

  sequence->play_count = PBL_MIN(play_count, GDRAW_COMMAND_SEQUENCE_PLAY_COUNT_INFINITE_STORED);
}

uint32_t gdraw_command_sequence_get_total_duration(GDrawCommandSequence *sequence) {
  if (!sequence) {
    return 0;
  }

  if (sequence->play_count == GDRAW_COMMAND_SEQUENCE_PLAY_COUNT_INFINITE_STORED) {
    return PLAY_DURATION_INFINITE;
  }
  return prv_get_single_play_duration(sequence) * sequence->play_count;
}

uint32_t gdraw_command_sequence_get_num_frames(GDrawCommandSequence *sequence) {
  if (!sequence) {
    return 0;
  }

  return sequence->num_frames;
}
