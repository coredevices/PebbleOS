/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/ui/alloc.h
//! Widgets the application may allocate more room for than their size.

#pragma once

#include <stddef.h>

typedef enum UIObject {
  UIObject_Layer,
  UIObject_Window,
  UIObject_TextLayer,
  UIObject_BitmapLayer,
  UIObject_RotBitmapLayer,
  UIObject_InverterLayer,
  UIObject_ScrollLayer,
  UIObject_MenuLayer,
  UIObject_SimpleMenuLayer,
  UIObject_NumberWindow,
  UIObject_StatusBarLayer,
} UIObject;

//! The room allocated for @p object, of @p size bytes.
size_t ui_object_size(UIObject object, size_t size);

//! Allocates ui_object_size() bytes for @p object, NULL if they are not available.
void *ui_object_malloc(UIObject object, size_t size);

//! ui_object_malloc(), set to zero.
void *ui_object_zalloc(UIObject object, size_t size);
