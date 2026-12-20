/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/ui/ui.h>

bool phone_audio_attach(Window *window);
void phone_audio_open(ClickRecognizerRef recognizer, void *context);
void phone_audio_update(void);
void phone_audio_detach(void);
