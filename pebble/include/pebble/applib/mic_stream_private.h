/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/applib/mic_stream.h>
#include <pebble/observers/observers.h>

typedef struct MicStreamState {
  struct observer observer;
  MicStreamHandlers handlers;
  void *context;
  bool active;
  uint32_t stream_id; //!< Events from other streams are stale
} MicStreamState;

void mic_stream_state_init(MicStreamState *state);
