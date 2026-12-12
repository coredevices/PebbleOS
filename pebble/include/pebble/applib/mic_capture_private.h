/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/applib/mic_capture.h>
#include <pebble/observers/observers.h>

typedef struct MicCaptureState {
  struct observer observer;
  MicCaptureHandlers handlers;
  void *context;
  uint32_t session;
  int16_t *frame; //!< One frame on the app heap, too large for the app stack
  bool in_data_handler;
} MicCaptureState;

void mic_capture_state_init(MicCaptureState *state);
