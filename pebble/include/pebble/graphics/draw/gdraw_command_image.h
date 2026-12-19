/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/draw_command.h>
#include <pebble/graphics/draw/gdraw_command_list.h>

//! @file graphics/gdraw_command_image.h
//! Defines the functions to manipulate \ref GDrawCommandImage objects
//! @addtogroup Graphics
//! @{
//!   @addtogroup DrawCommand Draw Commands
//!   @{

struct GDrawCommandImage;

//! @internal
//! Copies a GDrawCommandImage into a memory buffer. The buffer length must be equal to or larger
//! than the source image.
//! @param buffer A buffer that will become a copy of the source image
//! @param buffer_length Size of the buffer in bytes
//! @param image GDrawCommandImage that will be copied from
//! @return true if the image was copied over
bool gdraw_command_image_copy(void *buffer, size_t buffer_length, GDrawCommandImage *image);

//! @internal
//! Use to validate an image read from flash or copied from serialized data
//! @param size Size of the frame structure in memory, in bytes
bool gdraw_command_image_validate(GDrawCommandImage *image, size_t size);

//! Draw an image after being processed by the passed in processor
//! @param ctx The destination graphics context in which to draw
//! @param image Image to draw
//! @param offset Offset from draw context origin to draw the image
//! @param processor Contains function pointers to draw modified commands in the image
void gdraw_command_image_draw_processed(GContext *ctx, GDrawCommandImage *image, GPoint offset,
                                        GDrawCommandProcessor *processor);

//! @internal
//! Get the size, in bytes, of the image in memory
size_t gdraw_command_image_get_data_size(GDrawCommandImage *image);

//!   @} // end addtogroup DrawCommand
//! @} // end addtogroup Graphics
