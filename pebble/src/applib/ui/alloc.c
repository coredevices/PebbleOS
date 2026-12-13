/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/graphics/ui/action_bar_layer.h>
#include <pebble/graphics/ui/alloc.h>
#include <pebble/graphics/ui/bitmap_layer.h>
#include <pebble/graphics/ui/inverter_layer.h>
#include <pebble/graphics/ui/menu_layer.h>
#include <pebble/graphics/ui/number_window.h>
#include <pebble/graphics/ui/rotate_bitmap_layer.h>
#include <pebble/graphics/ui/scroll_layer.h>
#include <pebble/graphics/ui/simple_menu_layer.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>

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
