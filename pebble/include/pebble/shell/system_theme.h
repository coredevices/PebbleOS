/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/platform.h>
#include <pebble/applib/preferred_content_size.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/theme.h>

//! System Theme Text Style is a font collection used to unify text styles across the system.
//! It contains a variety of different font sizes for use in an application, each meant for a
//! distinct class of use cases. Each font type will resize based on the user's preferences.
//! Consumers should attempt to have a complete mapping of their font types to the system style.

//! @param font The desired font class to obtain a font key of.
//! @return The font key of the font class using the user's preferred content size.
const char *system_theme_get_font_key(TextStyleFont font);

//! @param size The desired content size.
//! @param font The desired font class to obtain a font key of.
//! @return The font key of the given content size and font class.
const char *system_theme_get_font_key_for_size(PreferredContentSize size, TextStyleFont font);

//! Looks up the font key of a content size and font class.
//! @param[out] key The font key.
//! @return 0, or -EINVAL if @p content_size or @p font is out of bounds.
int system_theme_lookup_font_key(PreferredContentSize content_size, TextStyleFont font,
                                 const char **key);

//! @return true if the current process renders the system UI: a system app or a kernel task.
bool system_theme_process_is_system(void);

//! @param content_size The user's desired content size.
void system_theme_set_content_size(PreferredContentSize content_size);

//! @param size The \ref PreferredContentSize to convert from the host to the current runtime
//! platform
//! @return The input \ref PreferredContentSize converted from the host to the current runtime
//! platform
PreferredContentSize system_theme_convert_host_content_size_to_runtime_platform(
    PreferredContentSize size);

//! Sets the effective dark mode returned by \ref system_theme_is_dark_mode. Only for the dark
//! mode updater, which also announces the change.
void system_theme_set_dark_mode(bool dark_mode);

//! @return The effective dark mode, whatever the current process.
bool system_theme_get_dark_mode(void);

//! Published when the effective dark mode flips, whether the cause is the mode pref or the
//! schedule. Subscribers read the new state with sys_dark_mode_is_active().
PBL_WIRE_CHANNEL_DECLARE(dark_mode_chan);
