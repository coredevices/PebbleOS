/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! The display is @p width x @p height: scrolling keeps the finger on it.
void pbl_touch_sdl__bottom_init(int width, int height);

//! The touchscreen is pressed at (@p x, @p y), in display coordinates, or released. Called by
//! the bottom, on the main thread.
void pbl_touch_sdl__changed(bool pressed, int x, int y);
