/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pebble/services/mic_manager.h>

//! Records from the board microphone and hands frames of @p buffer_len samples to @p handler on
//! SysWorkq. The buffer is owned by the source until mic_source_stop() returns.
bool mic_source_start(MicDataHandlerCB handler, void *context, int16_t *buffer, size_t buffer_len);

//! Stops the microphone and hands the samples still queued to the handler, the last frame padded
//! with silence. Call it on SysWorkq, where the handler runs, until it returns false; then stop.
//! @return true if more frames are left, as it hands over a batch at a time
bool mic_source_drain(void);

//! Stops recording, dropping what is still queued. No handler runs once it returns.
void mic_source_stop(void);
