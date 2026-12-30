/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/draw/gdraw_command.h>
#include <pebble/resource/resource.h>

//! @addtogroup Graphics
//! @{

//! @addtogroup DrawCommand
//! @{

//! @internal
//! Use to check the file signature on a PDC resource
bool gdraw_command_resource_is_valid(ResAppNum res_app, uint32_t resource_id,
                                     uint32_t expected_signature, uint32_t *data_size);

//! @}

//! @}
