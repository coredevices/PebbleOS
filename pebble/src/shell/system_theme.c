/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>
#include <pbl/util/testing.h>

#include <pebble/applib/dark_mode_service.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/system_theme.h>
#include <pebble/shell/system_theme_style.h>
#include <pebble/syscall/syscall.h>
#include <pebble/ui/system_icons.h>
#include <resource/resource_ids.auto.h>

////////////////////
// Helpers

int system_theme_lookup_font_key(PreferredContentSize content_size, TextStyleFont font,
                                 const char **key) {
  if (content_size >= NumPreferredContentSizes) {
    PBL_LOG_ERR("Requested a content size that is out of bounds (%d)", content_size);
    return -EINVAL;
  }
  if (font >= TextStyleFontCount) {
    PBL_LOG_ERR("Requested a style font that is out of bounds (%d)", font);
    return -EINVAL;
  }
  *key = system_theme_get_style_for_size(content_size)->fonts[font];
  return 0;
}

////////////////////
// Public API

// *** WARNING WARNING WARNING ***
// Be very careful when modifying this syscall. It currently returns a pointer
// to constant data in flash, which unprivileged apps are allowed to read. But
// if the data pointed to is ever moved to RAM, the syscall will need to be
// changed to copy the data into a caller-provided buffer. Unprivileged apps
// are not allowed to read kernel RAM, so they will fault if they attempt to
// dereference a pointer into kernel RAM.
PBL_SYSCALL(const char *, system_theme_get_font_key, (VAL, TextStyleFont, font)) {
  const char *key;
  if (system_theme_lookup_font_key(system_theme_get_content_size(), font, &key) < 0) {
    from_user ? pbl_syscall_fail() : pbl_panic();
  }
  return key;
}

// *** WARNING WARNING WARNING ***
// Be very careful when modifying this syscall. It currently returns a pointer
// to constant data in flash, which unprivileged apps are allowed to read.
PBL_SYSCALL(const char *, system_theme_get_font_key_for_size,
            (VAL, PreferredContentSize, content_size), (VAL, TextStyleFont, font)) {
  const PreferredContentSize size_on_runtime_platform =
      system_theme_convert_host_content_size_to_runtime_platform(content_size);
  const char *key;
  if (system_theme_lookup_font_key(size_on_runtime_platform, font, &key) < 0) {
    from_user ? pbl_syscall_fail() : pbl_panic();
  }
  return key;
}

GFont system_theme_get_font(TextStyleFont font) {
  return fonts_get_system_font(system_theme_get_font_key(font));
}

GFont system_theme_get_font_for_size(PreferredContentSize size, TextStyleFont font) {
  return fonts_get_system_font(system_theme_get_font_key_for_size(size, font));
}

GFont system_theme_get_font_for_default_size(TextStyleFont font) {
  return fonts_get_system_font(
      system_theme_get_font_key_for_size(PreferredContentSizeDefault, font));
}

bool system_theme_process_is_system(void) {
  const PebbleTask task = pebble_task_get_current();
  if (task != PebbleTask_App && task != PebbleTask_Worker) {
    // Kernel / other tasks are always treated as system
    return true;
  }
  const ProcessAppSDKType sdk_type =
      process_metadata_get_app_sdk_type(sys_process_manager_get_current_process_md());
  return sdk_type == ProcessAppSDKType_System;
}

PBL_SYSCALL(bool, system_theme_is_system_ui) {
  return system_theme_process_is_system();
}

//! Effective dark mode, kept up to date by the dark mode updater
static bool s_dark_mode;

PBL_WIRE_USER_CHANNEL_DEFINE(dark_mode_chan);

void system_theme_set_dark_mode(bool dark_mode) {
  s_dark_mode = dark_mode;
}

bool system_theme_get_dark_mode(void) {
  return s_dark_mode;
}

PBL_SYSCALL(bool, system_theme_is_dark_mode) {
  return system_theme_get_dark_mode() && system_theme_process_is_system();
}

PBL_SYSCALL(bool, sys_dark_mode_is_active) {
  return system_theme_get_dark_mode();
}

GColor system_theme_get_bg_color(void) {
  return system_theme_is_dark_mode() ? GColorBlack : GColorWhite;
}

GColor system_theme_get_fg_color(void) {
  return system_theme_is_dark_mode() ? GColorWhite : GColorBlack;
}

PBL_SYSCALL(GColor, system_theme_get_highlight_color) {
  if (!system_theme_process_is_system()) {
    return GColorBlack;
  }
  return shell_prefs_get_theme_highlight_color();
}

static const PreferredContentSize s_platform_default_content_sizes[] = {
  [PlatformTypeAplite] = PreferredContentSizeMedium,
  [PlatformTypeBasalt] = PreferredContentSizeMedium,
  [PlatformTypeChalk] = PreferredContentSizeMedium,
  [PlatformTypeDiorite] = PreferredContentSizeMedium,
  [PlatformTypeEmery] = PreferredContentSizeLarge,
  [PlatformTypeFlint] = PreferredContentSizeMedium,
  [PlatformTypeGabbro] = PreferredContentSizeLarge,
};

PBL_T_STATIC PreferredContentSize prv_convert_content_size_between_platforms(
    PreferredContentSize size, PlatformType from_platform, PlatformType to_platform) {
  const size_t num_platform_default_content_sizes =
      PBL_ARRAY_SIZE(s_platform_default_content_sizes);
  PBL_ASSERTN(from_platform < num_platform_default_content_sizes);
  PBL_ASSERTN(to_platform < num_platform_default_content_sizes);

  const PreferredContentSize from_platform_default_size =
      s_platform_default_content_sizes[from_platform];
  const PreferredContentSize to_platform_default_size =
      s_platform_default_content_sizes[to_platform];
  const int resulting_size = size + (to_platform_default_size - from_platform_default_size);
  return (PreferredContentSize)PBL_CLAMP(resulting_size, 0, (NumPreferredContentSizes - 1));
}

PreferredContentSize system_theme_get_default_content_size_for_runtime_platform(void) {
  const PlatformType runtime_platform = process_manager_current_platform();
  return prv_convert_content_size_between_platforms(PreferredContentSizeDefault,
                                                    PBL_PLATFORM_TYPE_CURRENT, runtime_platform);
}

PreferredContentSize system_theme_convert_host_content_size_to_runtime_platform(
    PreferredContentSize size) {
  const PlatformType runtime_platform = process_manager_current_platform();
  return prv_convert_content_size_between_platforms(size, PBL_PLATFORM_TYPE_CURRENT,
                                                    runtime_platform);
}

const SystemThemeMenuCellStyle *system_theme_get_menu_cell_style(PreferredContentSize size) {
  return &system_theme_get_style_for_size(size)->menu_cell;
}

bool system_theme_uses_preferred_content_size(void) {
  // Third-party apps keep the runtime platform's default size so their layouts are unaffected by
  // the user's preferred content size
  return (pebble_task_get_current() != PebbleTask_App) ||
         app_install_id_from_system(sys_process_manager_get_current_process_id());
}

bool system_theme_is_dark_for_process(void) {
  return system_theme_is_system_ui() ? system_theme_is_dark_mode() : dark_mode_service_peek();
}

bool system_theme_get_menu_scroll_wrap_around(void) {
#ifdef CONFIG_SHELL_PREFS
  // Prefs are only readable from system UI
  return system_theme_is_system_ui() && shell_prefs_get_menu_scroll_wrap_around_enable();
#else
  return false;
#endif
}

static const char *const s_text_layer_default_fonts[NumPreferredContentSizes] = {
  //! @note this is the same as Medium until Small is designed
  [PreferredContentSizeSmall] = FONT_KEY_GOTHIC_14_BOLD,
  [PreferredContentSizeMedium] = FONT_KEY_GOTHIC_14_BOLD,
  [PreferredContentSizeLarge] = FONT_KEY_GOTHIC_18_BOLD,
  //! @note this is the same as Large until ExtraLarge is designed
  [PreferredContentSizeExtraLarge] = FONT_KEY_GOTHIC_18_BOLD,
};

GFont system_theme_get_widget_font(UIWidgetFont font) {
  switch (font) {
    case UIWidgetFont_TextLayer:
      return fonts_get_system_font(
          s_text_layer_default_fonts[system_theme_get_default_content_size_for_runtime_platform()]);
    case UIWidgetFont_MenuCellTitle:
      return fonts_get_system_font(FONT_KEY_GOTHIC_28);
    case UIWidgetFont_MenuCellHeader:
    case UIWidgetFont_NumberWindowLabel:
      return fonts_get_system_font((font == UIWidgetFont_MenuCellHeader) ? FONT_KEY_GOTHIC_14_BOLD
                                                                         : FONT_KEY_GOTHIC_24_BOLD);
    case UIWidgetFont_NumberWindowValue:
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
      return fonts_get_system_font(FONT_KEY_BITHAM_34_MEDIUM_NUMBERS);
#else
      return fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
#endif
  }
  return fonts_get_fallback_font();
}

bool system_theme_init_widget_image(UIWidgetImage image, GBitmap *bitmap) {
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
  switch (image) {
    case UIWidgetImage_ActionMenuFadeTop:
      return gbitmap_init_with_resource_system(bitmap, SYSTEM_APP,
                                               RESOURCE_ID_ACTION_MENU_FADE_TOP);
    case UIWidgetImage_ActionMenuFadeBottom:
      return gbitmap_init_with_resource_system(bitmap, SYSTEM_APP,
                                               RESOURCE_ID_ACTION_MENU_FADE_BOTTOM);
  }
#endif
  return false;
}

const GBitmap *system_theme_get_widget_icon(UIWidgetIcon icon) {
  switch (icon) {
    case UIWidgetIcon_NumberWindowUp:
      return &s_bar_icon_up_bitmap;
    case UIWidgetIcon_NumberWindowDown:
      return &s_bar_icon_down_bitmap;
    case UIWidgetIcon_NumberWindowSelect:
      return &s_bar_icon_check_bitmap;
  }
  return nullptr;
}
