/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/graphics/ui/action_bar_layer.h>
#include <pebble/graphics/ui/action_menu_window_private.h>
#include <pebble/graphics/ui/alloc.h>
#include <pebble/graphics/ui/bitmap_layer.h>
#include <pebble/graphics/ui/content_indicator_private.h>
#include <pebble/graphics/ui/inverter_layer.h>
#include <pebble/graphics/ui/menu_layer.h>
#include <pebble/graphics/ui/menu_layer_private.h>
#include <pebble/graphics/ui/number_window.h>
#include <pebble/graphics/ui/rotate_bitmap_layer.h>
#include <pebble/graphics/ui/scroll_layer.h>
#include <pebble/graphics/ui/simple_menu_layer.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_stack_private.h>

APPLIB_TYPE_SIZE(Layer, 52, 60);
APPLIB_TYPE_SIZE(Window, 92, 100);
APPLIB_TYPE_SIZE(TextLayer, 68, 92);
APPLIB_TYPE_SIZE(BitmapLayer, 60, 76);
APPLIB_TYPE_SIZE(RotBitmapLayer, 76, 96);
APPLIB_TYPE_SIZE(InverterLayer, 52, 52);
APPLIB_TYPE_SIZE(ScrollLayer, 220, 228);
APPLIB_TYPE_SIZE(MenuLayer, 404, 476);
APPLIB_TYPE_SIZE(SimpleMenuLayer, 416, 520);
APPLIB_TYPE_SIZE(NumberWindow, 352, 568);
APPLIB_TYPE_SIZE(StatusBarLayer, 112, 200);

// Allocated at their own size, within the budget of the SDK apps
APPLIB_TYPE_SIZE(ActionBarLayer, 0, 172);
APPLIB_TYPE_SIZE(ActionMenuItem, 0, 20);
APPLIB_TYPE_SIZE(ActionMenuLevel, 0, 32);
APPLIB_TYPE_SIZE(ActionMenuData, 0, 958);
APPLIB_TYPE_SIZE(AnimationContext, 0, 16);
APPLIB_TYPE_SIZE(ContentIndicator, 0, 108);
APPLIB_TYPE_SIZE(MenuRenderIterator, 104, 112);
APPLIB_TYPE_SIZE(WindowStackItem, 16, 32);

// Apps get the room their SDK was built with
size_t ui_object_size(UIObject object, size_t size) {
  switch (object) {
    case UIObject_Layer:
      return applib_type_size(Layer);
    case UIObject_Window:
      return applib_type_size(Window);
    case UIObject_TextLayer:
      return applib_type_size(TextLayer);
    case UIObject_BitmapLayer:
      return applib_type_size(BitmapLayer);
    case UIObject_RotBitmapLayer:
      return applib_type_size(RotBitmapLayer);
    case UIObject_InverterLayer:
      return applib_type_size(InverterLayer);
    case UIObject_ScrollLayer:
      return applib_type_size(ScrollLayer);
    case UIObject_MenuLayer:
      return applib_type_size(MenuLayer);
    case UIObject_SimpleMenuLayer:
      return applib_type_size(SimpleMenuLayer);
    case UIObject_NumberWindow:
      return applib_type_size(NumberWindow);
    case UIObject_StatusBarLayer:
      return applib_type_size(StatusBarLayer);
  }
  return size;
}

void *ui_object_malloc(UIObject object, size_t size) {
  return applib_malloc(ui_object_size(object, size));
}

void *ui_object_zalloc(UIObject object, size_t size) {
  return applib_zalloc(ui_object_size(object, size));
}
