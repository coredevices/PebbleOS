/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pebble/graphics/ui/window_manager.h>
#include <pebble/ui/modals/modal_manager.h>

//! Whether @p window is on the app's window stack.
bool window_manager_is_app_window(Window *window);

//! The window stack windows of @p priority are pushed on, in the calling task: the app's on the
//! app task, the modal stack of @p priority on the kernel's.
WindowStack *window_manager_get_window_stack(ModalPriority priority);
