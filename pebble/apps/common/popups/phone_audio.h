/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/ui/ui.h>

#if defined(CONFIG_SERVICE_BLUETOOTH_HANDSFREE) || defined(CONFIG_TOUCH)
#define PHONE_AUDIO_PICKER 1
#endif

bool phone_audio_attach(Window *window);
bool phone_audio_available(void);
void phone_audio_open(ClickRecognizerRef recognizer, void *context);
void phone_audio_update(void);
void phone_audio_detach(void);
