/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/display.h
//! What the graphics subsystem draws for, from its options.

#pragma once

#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
#define GRAPHICS_IF_COLOR_ELSE(if_true, if_false) (if_true)
#define GRAPHICS_IF_BW_ELSE(if_true, if_false)    (if_false)
#else
#define GRAPHICS_IF_COLOR_ELSE(if_true, if_false) (if_false)
#define GRAPHICS_IF_BW_ELSE(if_true, if_false)    (if_true)
#endif

#if CONFIG_GRAPHICS_DISPLAY_ROUND
#define GRAPHICS_IF_ROUND_ELSE(if_true, if_false) (if_true)
#define GRAPHICS_IF_RECT_ELSE(if_true, if_false)  (if_false)
#else
#define GRAPHICS_IF_ROUND_ELSE(if_true, if_false) (if_false)
#define GRAPHICS_IF_RECT_ELSE(if_true, if_false)  (if_true)
#endif
