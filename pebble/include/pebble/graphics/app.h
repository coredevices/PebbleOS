/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/app.h
//! What the graphics subsystem asks of the application about the running app.

#pragma once

#include <stdbool.h>

#include <pebble/graphics/draw/gtypes.h>

//! Whether the running app was made for the toolkit's original behaviour, which it keeps for it.
bool graphics_app_uses_original_behaviour(void);

//! A bitmap the running app handed to a widget, in the layout the subsystem draws: @p bitmap
//! itself, or @p copy filled in from it.
const GBitmap *graphics_app_bitmap(const GBitmap *bitmap, GBitmap *copy);

//! The context the calling process draws with.
GContext *graphics_context_get_current_context(void);

//! The OS uptime in ticks, at PBL_TICK_HZ, whatever the privileges of the caller.
uint64_t graphics_get_ticks(void);

//! The size of the display @p ctx draws for.
GSize graphics_context_get_framebuffer_size(GContext *ctx);
