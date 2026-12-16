/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <string.h>

#include <pebble/api/graphics_types.h>
#include <pebble/graphics/draw/gtypes.h>
#include <upng.h>

typedef struct GBitmapSequencePNGDecoderData {
  upng_t *upng;
  size_t read_cursor; // relative to file start, advanced to the control chunk of the next frame
  GColor8 *palette;   // required for palettized images (rgba)
  uint8_t palette_entries;
  apng_dispose_ops last_dispose_op;
  uint32_t previous_xoffset;
  uint32_t previous_yoffset;
  uint32_t previous_width;
  uint32_t previous_height;
} GBitmapSequencePNGDecoderData;

typedef struct GBitmapSequence {
  uint32_t resource_id;
  union {
    uint32_t flags;
    struct {
      bool header_loaded : 1;
      bool data_is_loaded_from_flash : 1;
      bool dispose_op_previous_warned : 1;
    };
  };
  GSize bitmap_size;               // Width & Height
  uint32_t play_count;             // Total number of times to play the sequence
  uint32_t play_index;             // Current number of times sequence was played
  uint32_t total_duration_ms;      // Duration of the animation in ms
  uint32_t total_frames;           // Total number of frames for the sequence
  uint32_t current_frame;          // Current frame in the sequence
  uint32_t current_frame_delay_ms; // Amount of time to display the current frame
  uint32_t elapsed_ms;             // Total elapsed time for the sequence

  // Stores internal decoder data
  union {
    GBitmapSequencePNGDecoderData png_decoder_data;
    // potential decoder data for future formats
  };
} GBitmapSequence;

//! @internal
GBitmapSequence *gbitmap_sequence_create_with_resource_system(uint32_t store, uint32_t resource_id);

//! @internal
//! This function gets the total duration in milliseconds of the \ref GBitmapSequence. This does
//! not include the play count, it only refers to the duration of playing one sequence.
//! @param bitmap_sequence Pointer to loaded bitmap sequence
//! @return The total duration in milliseconds of the \ref GBitmapSequence
uint32_t gbitmap_sequence_get_total_duration(GBitmapSequence *bitmap_sequence);
