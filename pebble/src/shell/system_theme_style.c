/* SPDX-FileCopyrightText: 2026 Scott Anderson */
/* SPDX-License-Identifier: Apache-2.0 */

//! The system UI's style sheet: every value that changes with the user's preferred content size.
//! This file holds data only, so tests can link the real values without the rest of the theme.

#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/platform.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/shell/system_theme_style.h>

#ifdef CONFIG_SYSTEM_RESOURCES_PACK
//! Space between a launcher glance and the display edge
#if PBL_DISPLAY_HEIGHT >= 200
#define LAUNCHER_GLANCE_INSET 10
#else
#define LAUNCHER_GLANCE_INSET PBL_IF_RECT_ELSE(6, 23)
#endif
#endif

//! Only the pack has 36 point fonts; without it only the default content size is used
#ifndef CONFIG_SYSTEM_RESOURCES_PACK
#define DIALOG_FONT_36      FONT_KEY_GOTHIC_28
#define DIALOG_FONT_36_BOLD FONT_KEY_GOTHIC_28_BOLD
#else
#define DIALOG_FONT_36      FONT_KEY_GOTHIC_36
#define DIALOG_FONT_36_BOLD FONT_KEY_GOTHIC_36_BOLD
#endif

static const SystemThemeStyle s_styles[NumPreferredContentSizes] = {
  [PreferredContentSizeSmall] =
      {
        .fonts =
            {
              [TextStyleFont_Header] = FONT_KEY_GOTHIC_18_BOLD,
              [TextStyleFont_HeaderRegular] = FONT_KEY_GOTHIC_18,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
              [TextStyleFont_Title] = FONT_KEY_GOTHIC_18_BOLD,
              [TextStyleFont_Body] = FONT_KEY_GOTHIC_18,
              [TextStyleFont_Subtitle] = FONT_KEY_GOTHIC_18_BOLD,
#endif
              [TextStyleFont_Caption] = FONT_KEY_GOTHIC_14,
              [TextStyleFont_Footer] = FONT_KEY_GOTHIC_14,
              //! @note this is the same as the Title key (as that's what it's cloned from) until
              //! Small
              //!       is designed
              [TextStyleFont_MenuCellTitle] = FONT_KEY_GOTHIC_18_BOLD,
              [TextStyleFont_MenuCellTitleRegular] = FONT_KEY_GOTHIC_18,
              //! @note this is the same as Medium until Small is designed
              [TextStyleFont_MenuCellSubtitle] = FONT_KEY_GOTHIC_18,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
              //! @note this is the same as Medium until Small is designed
              [TextStyleFont_TimeHeaderNumbers] = FONT_KEY_LECO_20_BOLD_NUMBERS,
#endif
              //! @note this is the same as Medium until Small is designed
              [TextStyleFont_TimeHeaderWords] = FONT_KEY_GOTHIC_14_BOLD,
              //! @note this is the same as Medium until Small is designed
              [TextStyleFont_PinSubtitle] = FONT_KEY_GOTHIC_18,
              //! @note this is the same as Medium until Small is designed
              [TextStyleFont_ParagraphHeader] = FONT_KEY_GOTHIC_14,
              [TextStyleFont_CardSubtitle] = FONT_KEY_GOTHIC_18_BOLD,
              [TextStyleFont_RecurringLabel] =
                  PBL_IF_RECT_ELSE(FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_14_BOLD),
              [TextStyleFont_PeekSubtitle] = FONT_KEY_GOTHIC_14,
            },
        .menu_cell =
            {
              .basic_cell_height = PBL_IF_RECT_ELSE(42, 44),
              .app_basic_cell_height = 44,
              .small_cell_height = 34,
              .horizontal_inset = 5,
              .title_subtitle_left_margin = 30,
            },
        //! @note this is the same as Medium until Small is designed
        .option_menu =
            {
#if PBL_RECT
              .double_line_cell_height = 56,
#endif
              .right_icon_spacing = PBL_IF_RECT_ELSE(7, 35),
            },
        .dialog =
            {
              .text_font_key = FONT_KEY_GOTHIC_18_BOLD,
              .text_max_lines = 2,
              .body_font_key = FONT_KEY_GOTHIC_18_BOLD,
              .header_font_key = FONT_KEY_GOTHIC_24_BOLD,
            },
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
        .launcher =
            {
              .title_font_key = FONT_KEY_GOTHIC_18_BOLD,
              .subtitle_font_key = FONT_KEY_GOTHIC_14,
              .glance_inset = LAUNCHER_GLANCE_INSET,
#if PBL_RECT
              .cell_height = SYSTEM_THEME_LAUNCHER_MIN_CELL_HEIGHT,
#else
              .focused_cell_height = SYSTEM_THEME_LAUNCHER_MIN_FOCUSED_CELL_HEIGHT,
              .unfocused_cell_height = SYSTEM_THEME_LAUNCHER_MIN_UNFOCUSED_CELL_HEIGHT,
#endif
            },
#endif
      },
  [PreferredContentSizeMedium] =
      {
        .fonts =
            {
              [TextStyleFont_Header] = FONT_KEY_GOTHIC_18_BOLD,
              [TextStyleFont_HeaderRegular] = FONT_KEY_GOTHIC_18,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
              [TextStyleFont_Title] = FONT_KEY_GOTHIC_24_BOLD,
              [TextStyleFont_Body] = FONT_KEY_GOTHIC_24_BOLD,
              [TextStyleFont_Subtitle] = FONT_KEY_GOTHIC_24_BOLD,
#endif
              [TextStyleFont_Caption] = FONT_KEY_GOTHIC_14,
              [TextStyleFont_Footer] = FONT_KEY_GOTHIC_18,
              [TextStyleFont_MenuCellTitle] = FONT_KEY_GOTHIC_24_BOLD,
              [TextStyleFont_MenuCellTitleRegular] = FONT_KEY_GOTHIC_24,
              [TextStyleFont_MenuCellSubtitle] = FONT_KEY_GOTHIC_18,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
              [TextStyleFont_TimeHeaderNumbers] = FONT_KEY_LECO_20_BOLD_NUMBERS,
#endif
              [TextStyleFont_TimeHeaderWords] = FONT_KEY_GOTHIC_14_BOLD,
              [TextStyleFont_PinSubtitle] = FONT_KEY_GOTHIC_18,
              [TextStyleFont_ParagraphHeader] = FONT_KEY_GOTHIC_14,
#if defined(CONFIG_PLATFORM_FLINT)
              [TextStyleFont_CardSubtitle] = FONT_KEY_GOTHIC_24_BOLD,
#else
              [TextStyleFont_CardSubtitle] = FONT_KEY_GOTHIC_18_BOLD,
#endif
              [TextStyleFont_RecurringLabel] =
                  PBL_IF_RECT_ELSE(FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_14_BOLD),
#if defined(CONFIG_PLATFORM_FLINT)
              [TextStyleFont_PeekSubtitle] = FONT_KEY_GOTHIC_18,
#else
              [TextStyleFont_PeekSubtitle] = FONT_KEY_GOTHIC_14,
#endif
            },
        .menu_cell =
            {
              .basic_cell_height = 44,
              .app_basic_cell_height = 44,
              .small_cell_height = 34,
              .horizontal_inset = 5,
              .title_subtitle_left_margin = 30,
            },
        .option_menu =
            {
#if PBL_RECT
              .double_line_cell_height = 56,
#endif
              .right_icon_spacing = PBL_IF_RECT_ELSE(7, 35),
            },
#if PBL_DISPLAY_HEIGHT >= 200
        .dialog =
            {
              .text_font_key = FONT_KEY_GOTHIC_24_BOLD,
              .text_max_lines = 2,
              .body_font_key = FONT_KEY_GOTHIC_18_BOLD,
              .header_font_key = FONT_KEY_GOTHIC_24_BOLD,
            },
#else
        .dialog =
            {
              .text_font_key = FONT_KEY_GOTHIC_24_BOLD,
              .text_max_lines = 2,
              .body_font_key = FONT_KEY_GOTHIC_24_BOLD,
              .header_font_key = FONT_KEY_GOTHIC_28_BOLD,
            },
#endif
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
        .launcher =
            {
              .title_font_key = FONT_KEY_GOTHIC_18_BOLD,
              .subtitle_font_key = FONT_KEY_GOTHIC_14,
              .glance_inset = LAUNCHER_GLANCE_INSET,
#if PBL_RECT
              .cell_height = SYSTEM_THEME_LAUNCHER_MIN_CELL_HEIGHT,
#else
              .focused_cell_height = SYSTEM_THEME_LAUNCHER_MIN_FOCUSED_CELL_HEIGHT,
              .unfocused_cell_height = SYSTEM_THEME_LAUNCHER_MIN_UNFOCUSED_CELL_HEIGHT,
#endif
            },
#endif
      },
  [PreferredContentSizeLarge] =
      {
        .fonts =
            {
              [TextStyleFont_Header] = FONT_KEY_GOTHIC_24_BOLD,
              [TextStyleFont_HeaderRegular] = FONT_KEY_GOTHIC_24,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
              [TextStyleFont_Title] = FONT_KEY_GOTHIC_28_BOLD,
              [TextStyleFont_Body] = FONT_KEY_GOTHIC_28,
              [TextStyleFont_Subtitle] = FONT_KEY_GOTHIC_28,
#endif
              [TextStyleFont_Caption] = FONT_KEY_GOTHIC_18,
              [TextStyleFont_Footer] = FONT_KEY_GOTHIC_18,
              [TextStyleFont_MenuCellTitle] = FONT_KEY_GOTHIC_24_BOLD,
              [TextStyleFont_MenuCellTitleRegular] = FONT_KEY_GOTHIC_24,
              [TextStyleFont_MenuCellSubtitle] = FONT_KEY_GOTHIC_24,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
              [TextStyleFont_TimeHeaderNumbers] = FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM,
#endif
              [TextStyleFont_TimeHeaderWords] = FONT_KEY_GOTHIC_18_BOLD,
              [TextStyleFont_PinSubtitle] = FONT_KEY_GOTHIC_24,
              [TextStyleFont_ParagraphHeader] = FONT_KEY_GOTHIC_18_BOLD,
#if defined(CONFIG_PLATFORM_FLINT)
              [TextStyleFont_CardSubtitle] = FONT_KEY_GOTHIC_28_BOLD,
#else
              [TextStyleFont_CardSubtitle] = FONT_KEY_GOTHIC_24_BOLD,
#endif
              [TextStyleFont_RecurringLabel] = FONT_KEY_GOTHIC_18_BOLD,
#if defined(CONFIG_PLATFORM_FLINT)
              [TextStyleFont_PeekSubtitle] = FONT_KEY_GOTHIC_24,
#else
              [TextStyleFont_PeekSubtitle] = FONT_KEY_GOTHIC_18,
#endif
            },
        .menu_cell =
            {
#if defined(CONFIG_PLATFORM_FLINT)
              .basic_cell_height = 60,
#else
              .basic_cell_height = PBL_IF_RECT_ELSE(50, 61),
#endif
              .app_basic_cell_height = 61,
              .small_cell_height = 42,
              .horizontal_inset = 10,
              .title_subtitle_left_margin = 34,
            },
        .option_menu =
            {
#if PBL_RECT
              .single_line_cell_height = 46,
#endif
              .top_inset = 1,
              .right_icon_spacing = PBL_IF_RECT_ELSE(10, 35),
              .text_inset_single = -1,
              .text_inset_multi = -3,
              .right_text_inset_with_icon = 4,
            },
#if PBL_DISPLAY_HEIGHT >= 200
        .dialog =
            {
              .text_font_key = FONT_KEY_GOTHIC_28,
              .text_max_lines = 2,
              .body_font_key = FONT_KEY_GOTHIC_24_BOLD,
              .header_font_key = FONT_KEY_GOTHIC_28_BOLD,
            },
#else
        .dialog =
            {
              .text_font_key = FONT_KEY_GOTHIC_28_BOLD,
              .text_max_lines = 3,
              .body_font_key = FONT_KEY_GOTHIC_28_BOLD,
              .header_font_key = DIALOG_FONT_36_BOLD,
            },
#endif
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
        .launcher =
            {
              .title_font_key = FONT_KEY_GOTHIC_24_BOLD,
              .subtitle_font_key = FONT_KEY_GOTHIC_18,
              .glance_inset = LAUNCHER_GLANCE_INSET,
              .title_margin_h = PBL_IF_RECT_ELSE(-3, 0),
#if PBL_RECT
              .cell_height = 50,
#else
              .focused_cell_height = 55,
              .unfocused_cell_height = 45,
#endif
            },
#endif
      },
  [PreferredContentSizeExtraLarge] = {
    .fonts =
        {
          [TextStyleFont_Header] = FONT_KEY_GOTHIC_28_BOLD,
          [TextStyleFont_HeaderRegular] = FONT_KEY_GOTHIC_28,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
          [TextStyleFont_Title] = FONT_KEY_GOTHIC_36_BOLD,
          [TextStyleFont_Body] = FONT_KEY_GOTHIC_36,
          [TextStyleFont_Subtitle] = FONT_KEY_GOTHIC_36,
#endif
          [TextStyleFont_Caption] = FONT_KEY_GOTHIC_24,
          [TextStyleFont_Footer] = FONT_KEY_GOTHIC_24,
          [TextStyleFont_MenuCellTitle] = FONT_KEY_GOTHIC_28_BOLD,
          [TextStyleFont_MenuCellTitleRegular] = FONT_KEY_GOTHIC_28,
          [TextStyleFont_MenuCellSubtitle] = FONT_KEY_GOTHIC_28,
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
          [TextStyleFont_TimeHeaderNumbers] = FONT_KEY_LECO_32_BOLD_NUMBERS,
#endif
          [TextStyleFont_TimeHeaderWords] = FONT_KEY_GOTHIC_24_BOLD,
          [TextStyleFont_PinSubtitle] = FONT_KEY_GOTHIC_28,
          [TextStyleFont_ParagraphHeader] = FONT_KEY_GOTHIC_24_BOLD,
          [TextStyleFont_CardSubtitle] = FONT_KEY_GOTHIC_28_BOLD,
          [TextStyleFont_RecurringLabel] = FONT_KEY_GOTHIC_24_BOLD,
          [TextStyleFont_PeekSubtitle] = FONT_KEY_GOTHIC_24,
        },
    .menu_cell =
        {
          .basic_cell_height = PBL_IF_RECT_ELSE(64, 85),
          .app_basic_cell_height = 85,
          .small_cell_height = 52,
          .horizontal_inset = 10,
          .title_subtitle_left_margin = 34,
        },
    .option_menu =
        {
#if PBL_RECT
          .single_line_cell_height = 56,
#endif
          .top_inset = 1,
          .right_icon_spacing = PBL_IF_RECT_ELSE(10, 35),
          .text_inset_single = -1,
          .text_inset_multi = -3,
          .right_text_inset_with_icon = 4,
        },
    .dialog =
        {
          .text_font_key = DIALOG_FONT_36,
          .text_max_lines = 3,
          .body_font_key = FONT_KEY_GOTHIC_28_BOLD,
          .header_font_key = DIALOG_FONT_36_BOLD,
        },
#ifdef CONFIG_SYSTEM_RESOURCES_PACK
    .launcher = {
      .title_font_key = FONT_KEY_GOTHIC_28_BOLD,
      .subtitle_font_key = FONT_KEY_GOTHIC_24,
      .glance_inset = LAUNCHER_GLANCE_INSET,
      .title_margin_h = PBL_IF_RECT_ELSE(-3, 0),
#if PBL_RECT
      .cell_height = 60,
#else
      .focused_cell_height = 66,
      .unfocused_cell_height = 56,
#endif
    },
#endif
  },
};

const SystemThemeStyle *system_theme_get_style_for_size(PreferredContentSize size) {
  return &s_styles[(size < NumPreferredContentSizes) ? size : PreferredContentSizeDefault];
}

const SystemThemeStyle *system_theme_get_style(void) {
  return system_theme_get_style_for_size(system_theme_get_content_size());
}
