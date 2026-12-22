/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/draw_command.h>
#include <pebble/graphics/draw/gdraw_command_image.h>
#include <pebble/resource/resource.h>

//! @addtogroup Graphics
//! @{

//! @addtogroup DrawCommand
//! @{

//! @internal
GDrawCommandImage *gdraw_command_image_create_with_resource_system(ResAppNum app_num,
                                                                   uint32_t resource_id);

//! @}

//! @}
