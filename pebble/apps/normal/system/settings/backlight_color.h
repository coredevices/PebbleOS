/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef CONFIG_BACKLIGHT_HAS_COLOR
//! Push the backlight color submenu of Settings > Display.
void settings_backlight_color_push(void);

//! Untranslated name of what a keyframe is pinned to
const char *backlight_anchor_label(uint8_t anchor);

//! `minute` of the day as the user reads times
void backlight_format_minute(char *buffer, size_t size, uint16_t minute);

//! Untranslated name of a backlight color
const char *backlight_color_label(uint32_t color);
#endif
