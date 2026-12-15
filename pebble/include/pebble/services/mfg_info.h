/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! @file mfg_info.h
//!
//! Stores information about the physical watch that is encoded during the manufacturing process.

#include <stddef.h>
#include <string.h>

#include <pebble/applib/app_watch_info.h>
#include <pebble/applib/graphics/gtypes.h>

// If you give these functions enough space, they will add the null-terminator for you

void mfg_info_get_serialnumber(char *serial_number, size_t serial_number_size);

void mfg_info_get_hw_version(char *serial_number, size_t serial_number_size);

//! @addtogroup Foundation
//! @{
//!   @addtogroup WatchInfo
//!   @{

//! Provides the color of the watch.
//! @return {@link WatchInfoColor} representing the color of the watch.
WatchInfoColor mfg_info_get_watch_color(void);

void mfg_info_set_watch_color(WatchInfoColor color);

//!   @} // end addtogroup WatchInfo
//! @} // end addtogroup Foundation

//! The number of bytes in our model name, including the null-terminator.
#define MFG_INFO_MODEL_STRING_LENGTH 16

//! Get the model string. Populates a supplied buffer with a null-terminated string.
//! @param buffer a character array that's at least MFG_INFO_MODEL_STRING_LENGTH in size
void mfg_info_get_model(char *buffer);

//! Set the model string to a new value.
//! @param model A null-terminated string that's at most MFG_INFO_MODEL_STRING_LENGTH bytes in
//!              length including the null-terminator. Longer strings will be truncated to fit.
void mfg_info_set_model(const char *model);

//! Get the stored haptics calibration, as the haptics driver produced it.
//! @param[out] cali buffer of PBL_HAPTICS_CALIBRATION_SIZE_MAX bytes
//! @return the size of the calibration, 0 if the unit has not been calibrated.
size_t mfg_info_get_haptics_cali(uint8_t *cali);

//! Store the haptics calibration, as the haptics driver produced it.
void mfg_info_set_haptics_cali(const uint8_t *cali, size_t len);
