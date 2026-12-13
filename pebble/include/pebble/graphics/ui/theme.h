/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/ui/theme.h
//! The look of the system UI, which the application provides.

#pragma once

#include <stdbool.h>

#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/content_size.h>

typedef enum TextStyleFont {
  //! Header is for metadata text that gives extra context for the user, such as which application
  //! a notification belongs to, or who sent a message. It is smaller than the body copy when
  //! readable, but always bold.
  TextStyleFont_Header,
  //! Non-bold counterpart of the header, for differentiating selected rows.
  TextStyleFont_HeaderRegular,
  //! Title is for prominent text that is usually the title or name of the content, giving context
  //! for the user such as the subject line of an email. It is comparable to the body, but
  //! always bold.
  TextStyleFont_Title,
  //! Body is for body text that can be long stretches of text, such as the body of an email.
  TextStyleFont_Body,
  //! Subtitle is for subtitle text that should be prominent, such as the title of a section in a
  //! larger content matter. Subtitle can also be used when the title should be large, but not
  //! prominent. It is comparable to the title, but not bold for the Larger theme.
  TextStyleFont_Subtitle,
  //! Caption is for a contextual description text of a subject in a larger content matter.
  //! It is usually smaller than the footer.
  TextStyleFont_Caption,
  //! Footer is for metadata text that the user may be interested in after consuming the main
  //! content, such as age of a notification. It is smaller than the body copy.
  TextStyleFont_Footer,
  //! For titles of menu cells that identify an item of a list.
  TextStyleFont_MenuCellTitle,
  //! Non-bold counterpart of a menu cell title, for differentiating selected rows.
  TextStyleFont_MenuCellTitleRegular,
  //! For subtitles of menu cells that provide auxiliary information about an item of a list.
  TextStyleFont_MenuCellSubtitle,
  //! Time Header Numbers is used specially by Timeline to display content time in extra bold e.g.
  //! 4:06 AM. It is comparable to the title.
  TextStyleFont_TimeHeaderNumbers,
  //! Time Header Words is used in conjunction with its numbers counterpart for AM PM. The size is
  //! significantly smaller than the numbers counterpart to display AM PM in capitals.
  TextStyleFont_TimeHeaderWords,
  //! Pin Subtitle is for subtitle text where the text box is small used specially by Timeline.
  //! It is smaller than the title and is not bold.
  TextStyleFont_PinSubtitle,
  //! Paragraph Header is for text that describes the content of a body paragraph. The size is
  //! smaller than both Body and Header.
  TextStyleFont_ParagraphHeader,
  //! Card Subtitle is for the subtitle of a timeline pin's details. It is smaller than the title.
  TextStyleFont_CardSubtitle,
  //! Recurring Label marks a calendar pin as a recurring event. It is comparable to the caption.
  TextStyleFont_RecurringLabel,
  //! Peek Subtitle is for the subtitle of the timeline peek, below its fixed size title.
  TextStyleFont_PeekSubtitle,

  TextStyleFontCount
} TextStyleFont;

typedef struct SystemThemeMenuCellStyle {
  int16_t basic_cell_height;
  //! Basic cell height for third-party apps, which keep the platform's default size
  int16_t app_basic_cell_height;
  int16_t small_cell_height;
  int16_t horizontal_inset;
  int16_t title_subtitle_left_margin;
} SystemThemeMenuCellStyle;

//! @param font The desired font class to obtain a font of.
//! @return The font of the font class using the user's preferred content size.
GFont system_theme_get_font(TextStyleFont font);

//! @param size The desired content size.
//! @param font The desired font class to obtain a font of.
//! @return The font of the given content size and font class.
GFont system_theme_get_font_for_size(PreferredContentSize size, TextStyleFont font);

//! @param font The desired font class for which to obtain a font for the runtime platform's default
//! size.
//! @return The font of the given font class for the runtime platform's default size.
GFont system_theme_get_font_for_default_size(TextStyleFont font);

//! @return The user's preferred content size.
PreferredContentSize system_theme_get_content_size(void);

//! @return The default content size for the current runtime platform
PreferredContentSize system_theme_get_default_content_size_for_runtime_platform(void);

//! @return true if the caller is system UI (a system app or a kernel task), which follows the
//! system theme. Third-party apps keep the documented SDK defaults.
bool system_theme_is_system_ui(void);

//! @return true if the current app context should render in dark mode (system apps only).
bool system_theme_is_dark_mode(void);

//! @return The background color appropriate for the current theme (black in dark mode on color
//!         displays, white otherwise).
GColor system_theme_get_bg_color(void);

//! @return The foreground color appropriate for the current theme (white in dark mode on color
//!         displays, black otherwise).
GColor system_theme_get_fg_color(void);

//! @return The default menu highlight (accent) color: the user's theme highlight color for system
//!         apps, GColorBlack for 3rd-party apps (their historical default).
GColor system_theme_get_highlight_color(void);

//! Fonts of the widgets
typedef enum UIWidgetFont {
  //! Default font of text layers
  UIWidgetFont_TextLayer,
  //! Title of menu cells drawn with menu_cell_title_draw()
  UIWidgetFont_MenuCellTitle,
  //! Header of menu sections drawn with menu_cell_basic_header_draw()
  UIWidgetFont_MenuCellHeader,
  //! Label of number windows
  UIWidgetFont_NumberWindowLabel,
  //! Value of number windows
  UIWidgetFont_NumberWindowValue,
} UIWidgetFont;

//! The font of @p font for the calling process.
GFont system_theme_get_widget_font(UIWidgetFont font);

//! Images of the widgets
typedef enum UIWidgetImage {
  //! Fade over the top of the scrolling text of an action menu item
  UIWidgetImage_ActionMenuFadeTop,
  //! Fade over the bottom of the scrolling text of an action menu item
  UIWidgetImage_ActionMenuFadeBottom,
} UIWidgetImage;

//! Initializes @p bitmap with @p image; deinitialize it with gbitmap_deinit().
//! @return Whether the image is available
bool system_theme_init_widget_image(UIWidgetImage image, GBitmap *bitmap);

//! Icons of the widgets
typedef enum UIWidgetIcon {
  //! Up button of number windows
  UIWidgetIcon_NumberWindowUp,
  //! Down button of number windows
  UIWidgetIcon_NumberWindowDown,
  //! Select button of number windows
  UIWidgetIcon_NumberWindowSelect,
} UIWidgetIcon;

//! The bitmap of @p icon.
const GBitmap *system_theme_get_widget_icon(UIWidgetIcon icon);

//! The sizes of menu cells at @p size.
const SystemThemeMenuCellStyle *system_theme_get_menu_cell_style(PreferredContentSize size);

//! Whether the calling process follows the user's preferred content size, rather than keeping the
//! default size of the display it was built for.
bool system_theme_uses_preferred_content_size(void);

//! Whether the dark variant of themed widgets is used by the calling process.
bool system_theme_is_dark_for_process(void);

//! Whether menus wrap around when scrolled past their ends.
bool system_theme_get_menu_scroll_wrap_around(void);
