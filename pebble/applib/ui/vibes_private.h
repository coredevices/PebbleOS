/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/services/vibe_pattern.h>

//! Plays a short effect at the default vibration strength, unless a pattern is playing.
//! @param effect The effect to play
void vibes_play_effect(VibeEffect effect);

//! Plays a short effect at a fraction of the default vibration strength, unless a pattern is
//! playing.
//! @param effect The effect to play
//! @param scale Percentage of the default vibration strength, up to 100
void vibes_play_effect_scaled(VibeEffect effect, uint8_t scale);

//! Vibrates at a fraction of the default vibration strength for a time, from now. Calling it again
//! before the time is up changes the strength and extends the time without stopping, so a
//! vibration can follow a gesture.
//! @param duration_ms Time to keep vibrating
//! @param scale Percentage of the default vibration strength, up to 100
void vibes_hold(uint32_t duration_ms, uint8_t scale);
