/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
//! Compatibility shim for the Chat app, ported from the Chat watchapp (Pebblegram's UI), an SDK
//! app that includes <pebble.h>, like the Weather app's shim. The AppMessage calls go to
//! chat_ds.c instead of the phone (see the end of this file).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// --- UI framework (umbrella: window, layer, text/bitmap/menu/scroll layers,
//     animation, click, app_window_stack, vibes, ...) ---
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/ui.h>
#include <pebble/graphics/ui/window_stack.h>

// --- Graphics ---
#include <pebble/applib/graphics/gbitmap_png.h>
#include <pebble/graphics/draw/gdraw_command_frame.h>
#include <pebble/applib/graphics/gdraw_command_image.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/draw/bitmap.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/text.h>
#include <pebble/applib/voice/dictation_session.h>

// --- Fonts ---

// --- App services / timers / events ---
#include <pebble/applib/app.h>
#include <pebble/applib/pbl_std/pbl_std.h> // pbl_override_localtime
#include <pebble/applib/preferred_content_size.h>

// --- Touch (firmware applib app-facing touch service: TouchEvent{type,x,y}) ---
#include <pebble/applib/touch_service.h>

// --- Persistent storage ---
#include <pebble/applib/persist.h>

// --- Process / app state / heap ---
#include <pebble/applib/app_malloc.h>
#include <pebble/process_state/app_state/app_state.h>

// --- Resources (real generated ids; replaces the stored-app pinned header) ---
#include <pebble/applib/applib_resource.h> // app-facing ResHandle resource API
#include <resource/resource_ids.auto.h>

// --- Misc utils the ported code uses ---
#include <time.h>

#include <pebble/services/clock.h>
#include <pbl/util/trig.h> // sin_lookup / cos_lookup / TRIG_MAX_ANGLE / TRIG_MAX_RATIO

#include <pebble/shell/system_theme.h>

// --- Window-stack call-site shims: the SDK names map 1:1 to the app-window
//     variants firmware apps must use. ---
#define window_stack_push(window, animated)   app_window_stack_push((window), (animated))
#define window_stack_pop(animated)            app_window_stack_pop((animated))
#define window_stack_pop_all(animated)        app_window_stack_pop_all((animated))
#define window_stack_remove(window, animated) app_window_stack_remove((window), (animated))
#define window_stack_get_top_window()         app_window_stack_get_top_window()

// ===========================================================================
// SDK→firmware applib SIGNATURE shims.
// The firmware applib passes GRect by const-pointer and uses out-params, while
// the SDK (which the ported code targets) passes GRect by value and returns it.
// The firmware ships `*_by_value` convenience variants that match the SDK
// signatures exactly, so we macro-map the SDK names onto them. Defined LAST,
// after all firmware headers are included (their declarations are processed
// before these function-like macros become active).
// ===========================================================================
#include <pbl/kernel/time.h> // pbl_realtime

#define layer_get_bounds(layer)     layer_get_bounds_by_value(layer)
#define layer_get_frame(layer)      layer_get_frame_by_value(layer)
#define layer_set_frame(layer, ...) layer_set_frame_by_value((layer), __VA_ARGS__)
#define menu_layer_set_callbacks(ml, ctx, ...) \
  menu_layer_set_callbacks_by_value((ml), (ctx), __VA_ARGS__)
// Variadic: a WindowHandlers brace-literal arg contains commas that the
// preprocessor would otherwise split into multiple macro arguments.
#define window_set_window_handlers(w, ...) window_set_window_handlers_by_value((w), __VA_ARGS__)
#define graphics_text_layout_get_content_size(...) \
  app_graphics_text_layout_get_content_size(__VA_ARGS__)
#define graphics_fill_rect(ctx, rect, rad, mask) \
  graphics_fill_round_rect_by_value((ctx), (rect), (rad), (mask))
#define graphics_draw_rect(ctx, rect) graphics_draw_rect_by_value((ctx), (rect))
#define graphics_draw_round_rect(ctx, rect, rad) \
  graphics_draw_round_rect_by_value((ctx), (rect), (rad))
static inline void prv_compat_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bmp, GRect rect) {
  (graphics_draw_bitmap_in_rect)(ctx, bmp, &rect);
}
#define graphics_draw_bitmap_in_rect(ctx, bmp, rect) \
  prv_compat_draw_bitmap_in_rect((ctx), (bmp), (rect))

// Raw resource loading: the firmware's bare resource_* take a ResAppNum; the
// app-facing applib_resource_* variants match the SDK's by-id/by-handle forms.
#define resource_get_handle(id)         applib_resource_get_handle(id)
#define resource_size(handle)           applib_resource_size(handle)
#define resource_load(handle, buf, max) applib_resource_load((handle), (buf), (max))
#define resource_load_byte_range(handle, start, buf, n) \
  applib_resource_load_byte_range((handle), (start), (buf), (n))

// App-task heap (the ported code uses the libc names). NOTE: the *_check variants
// Panic (kill the app) on OOM and never return NULL — any `if (!p)` after these is
// unreachable. Sites with a real fallback path (skip-the-effect scratch buffers,
// optional resource loads) must use malloc_try instead.
#undef calloc
#undef malloc
#undef free
#define calloc(n, sz)  app_calloc_check((n), (sz))
#define malloc(sz)     app_malloc_check(sz)
#define malloc_try(sz) app_malloc(sz)
#define free(p)        app_free(p)

// Current wall-clock epoch (ported code calls time(NULL)).
#define time(p) ((void)(p), pbl_realtime())
// localtime isn't linked for apps; the applib provides the override.
#define localtime(t) pbl_override_localtime(t)

#include <pebble/applib/app_light.h>
#include <pebble/applib/app_watch_info.h>
#include <pebble/applib/ui/action_menu_window.h>

#define light_enable(on)          app_light_enable(on)
#define action_menu_open(config)  app_action_menu_open(config)
#define APP_LOG(level, fmt, ...)  ((void)0)

// The SDK marks which APIs the firmware has; this firmware has the touch service (touch scrolling
// and Pebblegram's touch keyboard).
#define _PBL_API_EXISTS_touch_service_subscribe 1
// and the SDK's platform names, which the firmware calls CONFIG_PLATFORM_*.
#if defined(CONFIG_PLATFORM_EMERY) && !defined(PBL_PLATFORM_EMERY)
#define PBL_PLATFORM_EMERY 1
#endif
#if defined(CONFIG_PLATFORM_GABBRO) && !defined(PBL_PLATFORM_GABBRO)
#define PBL_PLATFORM_GABBRO 1
#endif

#include <pbl/logging/logging.h>
#include <pebble/apps/system/chat/chat_keys.h>
#include "resource_ids.pin.h"
#include "chat_ds.h"
