/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>
#include <pbl/profiler/profiler.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/applib/app.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/main_queue.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/graphics/draw/bitblt.h>
#include <pebble/graphics/draw/gcontext.h>
#include <pebble/popups/timeline/peek.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/compositor/compositor_display.h>
#include <pebble/shell/prefs.h>
#include <pebble/ui/modals/modal_manager.h>
#include <pebble/ui/system_ui.h>

PBL_PROFILER_NODE_DEFINE(compositor);

PBL_LOG_MODULE_DEFINE(service_compositor, CONFIG_SERVICE_COMPOSITOR_LOG_LEVEL);

// The number of pixels for a given row which get set to black to round the corner. These numbers
// are for the top-left corner, but can easily be translated to the other corners. This is used by

//! This is our root framebuffer that everything gets composited into.
static FrameBuffer s_framebuffer;

//! True while the system framebuffer still holds the last app frame as it was copied, so the
//! next app frame can copy only its dirty rectangle.
static bool s_app_framebuffer_mirrored;

//! The area a transparent modal drew over the last app frame, restored before it draws again.
static GRect s_modal_rect;

//! How the app framebuffer maps onto the display, looked up once per app frame.
typedef struct {
  bool matches_display; //!< the app framebuffer is the display's size
  bool squish_for_peek; //!< scaled to fit above the timeline peek
  bool shift_for_peek;  //!< shifted up above the timeline peek
} AppFrameFit;

//! Whether the current app frame's fit copies pixels one to one.
static bool s_app_frame_verbatim;

//! Set by the completion of a flush whose rows did not reach the panel.
static bool s_flush_failed;

//! A transition to the app keeps the app's frame until it finishes
static bool s_app_framebuffer_held;

typedef enum {
  //! Render the app with no transparent modals straight through
  CompositorState_App,
  //! Render the opaque modal straight through
  CompositorState_Modal,
  //! Render the app with transparent modals straight through
  CompositorState_AppAndModal,
  //!< Waiting for the app to render itself so we can start the transition
  CompositorState_AppTransitionPending,
  //!< Compositor is running a transition animation
  CompositorState_Transitioning,
} CompositorState;

//! Deferred render struct is used to handle a render event initiated while a display update is in
//! progress and the update is non-blocking on the platform (ie. snowy/bobby smiles).
typedef struct {
  struct {
    bool pending;
    AnimationProgress progress;
  } animation;
  struct {
    bool pending;
  } transition_complete;
  struct {
    bool pending;
  } app;
  struct {
    bool pending;
    const CompositorTransition *compositor_animation;
  } transition_start;
} DeferredRender;

typedef struct {
  Animation *animation;
  const CompositorTransition *impl;
  GPoint modal_offset;
} CompositorTransitionState;

static CompositorState s_state;

static DeferredRender s_deferred_render;

static CompositorTransitionState s_animation_state;

static bool s_framebuffer_frozen;
static CompositorFrozenCallback s_frozen_callback;
static void *s_frozen_callback_data;

//! Animation .update function for the AnimationImplementation we use to drive our transitions.
//! Wraps the .update function of the current CompositorTransition.
static void prv_animation_update(Animation *animation, const AnimationProgress distance_normalized);

//! Call this function whenever a transition completes to change the state to one of the stable
//! states (CompositorState_App or CompositorState_Modal).
static void prv_finish_transition(void);

static AppFrameFit prv_get_app_frame_fit(void);
static bool prv_app_frame_fit_is_verbatim(const AppFrameFit *fit);
static void prv_scaled_app_fb_copy(const GRect update_rect, bool copy_relative_to_origin,
                                   int16_t offset_y, const AppFrameFit *fit);

void compositor_init(void) {
  compositor_display_init();

  const GSize fb_size = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  framebuffer_init(&s_framebuffer, &fb_size);
  framebuffer_clear(&s_framebuffer);

  s_state = CompositorState_App;
  s_app_framebuffer_mirrored = false;
  s_modal_rect = GRectZero;

  s_deferred_render = (DeferredRender){.animation.pending = false, .app.pending = false};

  s_animation_state = (CompositorTransitionState){};

  s_framebuffer_frozen = false;
  s_app_framebuffer_held = false;
  s_frozen_callback = nullptr;
  s_frozen_callback_data = nullptr;
}

// Helper functions to make implementing transitions easier
///////////////////////////////////////////////////////////

void compositor_app_framebuffer_fill_callback(GContext *ctx, int16_t y, Fixed_S16_3 x_range_begin,
                                              Fixed_S16_3 x_range_end, Fixed_S16_3 delta_begin,
                                              Fixed_S16_3 delta_end, void *user_data) {
  const GPoint *offset = user_data ?: &GPointZero; // User data has left the building
  GBitmap app_framebuffer = compositor_get_app_framebuffer_as_bitmap();
  const int16_t fb_width = app_framebuffer.bounds.size.w;
  const int16_t fb_height = app_framebuffer.bounds.size.h;

  const int16_t x1 = PBL_CLAMP(x_range_begin.integer - offset->x, 0, fb_width);
  const int16_t clipped_y = PBL_CLAMP(y - offset->y, 0, fb_height);
  const int16_t x2 = PBL_CLAMP(x_range_end.integer - offset->x, 0, fb_width);

  compositor_scaled_app_fb_copy(GRect(x1, clipped_y, x2 - x1, 1), true /* copy_relative_to_origin */
  );
}

void compositor_set_modal_transition_offset(GPoint modal_offset) {
  s_animation_state.modal_offset = modal_offset;
}

//! Clears the app framebuffer's dirty rectangle. Written directly: framebuffer_reset_dirty()
//! asserts on the size field, which lives in app memory.
static void prv_reset_app_framebuffer_dirty(FrameBuffer *app_framebuffer) {
  app_framebuffer->dirty_rect = GRectZero;
  app_framebuffer->is_dirty = false;
}

//! Renders the transparent modal over the app frame and remembers the area it drew.
static void prv_render_modal_over_app(void) {
  const bool was_dirty = s_framebuffer.is_dirty;
  const GRect dirty_rect = s_framebuffer.dirty_rect;
  framebuffer_reset_dirty(&s_framebuffer);
  compositor_render_modal();
  s_modal_rect = s_framebuffer.is_dirty ? s_framebuffer.dirty_rect : GRectZero;
  if (was_dirty) {
    framebuffer_mark_dirty_rect(&s_framebuffer, dirty_rect);
  }
}

#ifdef CONFIG_SERVICE_COMPOSITOR_PARTIAL_FRAMES
#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
//! The two alpha bits never reach the panel, and a driver converting rows in place for the panel
//! may clear them, so they are left out of the comparison.
#define PIXEL_COMPARE_MASK 0x3F3F3F3Fu
#else
#define PIXEL_COMPARE_MASK 0xFFFFFFFFu
#endif

//! Whether two rows differ over the bytes [byte0, byte1], a word at a time once aligned.
//! Nothing outside that range is read.
static bool prv_rows_differ(const uint8_t *a, const uint8_t *b, size_t byte0, size_t byte1) {
  const uint8_t byte_mask = PIXEL_COMPARE_MASK & 0xFFu;
  const uint8_t *pa = a + byte0;
  const uint8_t *pb = b + byte0;
  size_t n = byte1 - byte0 + 1;
  if ((((uintptr_t)pa ^ (uintptr_t)pb) & 3) == 0) {
    for (; n > 0 && ((uintptr_t)pa & 3) != 0; n--) {
      if (((*pa++ ^ *pb++) & byte_mask) != 0) {
        return true;
      }
    }
    const uint32_t *wa = (const uint32_t *)pa;
    const uint32_t *wb = (const uint32_t *)pb;
    for (; n >= 4; n -= 4) {
      if (((*wa++ ^ *wb++) & PIXEL_COMPARE_MASK) != 0) {
        return true;
      }
    }
    pa = (const uint8_t *)wa;
    pb = (const uint8_t *)wb;
  }
  for (; n > 0; n--) {
    if (((*pa++ ^ *pb++) & byte_mask) != 0) {
      return true;
    }
  }
  return false;
}

//! Narrows rect to the rows where the app framebuffer differs from the system framebuffer, which
//! still holds the previous frame. False when no row differs.
static bool prv_narrow_to_changed_rows(GRect *rect) {
  const GBitmap app_bitmap = compositor_get_app_framebuffer_as_bitmap();
  const GBitmap sys_bitmap = compositor_get_framebuffer_as_bitmap();
  const int16_t x_max = grect_get_max_x(rect) - 1;
  int16_t first = -1;
  int16_t last = -1;
  for (int16_t y = rect->origin.y; y < grect_get_max_y(rect); y++) {
    const GBitmapDataRowInfo app_row = gbitmap_get_data_row_info(&app_bitmap, y);
    const GBitmapDataRowInfo sys_row = gbitmap_get_data_row_info(&sys_bitmap, y);
    const int16_t x0 = PBL_MAX(rect->origin.x, app_row.min_x);
    const int16_t x1 = PBL_MIN(x_max, app_row.max_x);
    if (x0 > x1) {
      continue;
    }
    // Only the bytes holding those columns are read; round displays pack each row to its extent
    const size_t byte0 = ((size_t)x0 * CONFIG_SCREEN_COLOR_DEPTH_BITS) / 8;
    const size_t byte1 =
        ((size_t)x1 * CONFIG_SCREEN_COLOR_DEPTH_BITS + CONFIG_SCREEN_COLOR_DEPTH_BITS - 1) / 8;
    if (prv_rows_differ(app_row.data, sys_row.data, byte0, byte1)) {
      if (first < 0) {
        first = y;
      }
      last = y;
    }
  }
  if (first < 0) {
    return false;
  }
  rect->origin.y = first;
  rect->size.h = last - first + 1;
  return true;
}

//! Copies only what changed within what the app marked dirty plus what a transparent modal drew
//! over the last frame, while the system framebuffer still holds that frame. False when a full
//! composite is needed.
static bool prv_render_app_dirty_rect(const AppFrameFit *fit) {
  if ((s_state != CompositorState_App && s_state != CompositorState_AppAndModal) ||
      !s_app_framebuffer_mirrored || !prv_app_frame_fit_is_verbatim(fit)) {
    return false;
  }

  FrameBuffer *app_framebuffer = app_state_get_framebuffer();
  GRect rect = app_framebuffer->is_dirty ? app_framebuffer->dirty_rect : GRectZero;
  prv_reset_app_framebuffer_dirty(app_framebuffer);

  // The rectangle comes from app memory and is not trusted until clipped
  const GRect display_rect = GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  grect_standardize(&rect);
  grect_clip(&rect, &display_rect);
  if (rect.size.w <= 0 || rect.size.h <= 0) {
    rect = GRectZero;
  }
  if (!grect_is_empty(&s_modal_rect)) {
    rect = grect_is_empty(&rect) ? s_modal_rect : grect_union(&rect, &s_modal_rect);
    grect_clip(&rect, &display_rect);
  }
#ifdef CONFIG_SERVICE_COMPOSITOR_PARTIAL_FRAMES_WHOLE_SCREEN
  // The comparison alone decides what changed, whatever the app marked
  rect = display_rect;
#endif
  if (!grect_is_empty(&rect) && prv_narrow_to_changed_rows(&rect)) {
    prv_scaled_app_fb_copy(rect, true /* copy_relative_to_origin */, 0 /* offset_y */, fit);
    framebuffer_mark_dirty_rect(&s_framebuffer, rect);
  }

  if (s_state == CompositorState_AppAndModal) {
    prv_render_modal_over_app();
  }
  return true;
}
#else
static bool prv_render_app_dirty_rect(const AppFrameFit *fit) {
  return false;
}
#endif

void compositor_render_app(void) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  PBL_PROFILER_NODE_START(compositor);

  const AppFrameFit fit = prv_get_app_frame_fit();
  s_app_frame_verbatim = prv_app_frame_fit_is_verbatim(&fit);
  if (prv_render_app_dirty_rect(&fit)) {
    PBL_PROFILER_NODE_STOP(compositor);
    return;
  }

  // Don't trust the size field within the app framebuffer as the app could modify it.
  GSize app_framebuffer_size;
  app_manager_get_framebuffer_size(&app_framebuffer_size);

  // Fill entire framebuffer with black first to avoid artifacts
  GBitmap dest_bitmap = compositor_get_framebuffer_as_bitmap();
  memset(dest_bitmap.addr, PBL_IF_COLOR_ELSE(GColorBlack.argb, 0),
         framebuffer_get_size_bytes(&s_framebuffer));

  prv_scaled_app_fb_copy(GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT),
                         false /* copy_relative_to_origin */, 0 /* offset_y */, &fit);
  prv_reset_app_framebuffer_dirty(app_state_get_framebuffer());

  if (s_state == CompositorState_AppAndModal) {
    prv_render_modal_over_app();
  }

  PBL_PROFILER_NODE_STOP(compositor);

  framebuffer_dirty_all(&s_framebuffer);
}

void compositor_render_modal(void) {
  GContext *ctx = system_ui_get_graphics_context();

  // We make this GDrawState static to save stack space, thus the declaration and init must be
  // performed on two separate lines because the initializer value is not constant
  static GDrawState prev_state;
  prev_state = ctx->draw_state;

  gpoint_add_eq(&ctx->draw_state.drawing_box.origin, s_animation_state.modal_offset);

  modal_manager_render(ctx);

  ctx->draw_state = prev_state;
}

// Compositor implementation
///////////////////////////////////////////////////////////

static void prv_notify_frozen(void) {
  if (!s_frozen_callback || compositor_display_update_in_progress()) {
    return;
  }
  CompositorFrozenCallback callback = s_frozen_callback;
  s_frozen_callback = nullptr;
  callback(s_frozen_callback_data);
}

PBL_T_STATIC void prv_handle_display_update_complete(bool success) {
  if (!success) {
    // The rows never reached the panel, so the next app frame must be sent whole
    s_flush_failed = true;
    s_app_framebuffer_mirrored = false;
  }
  if (s_deferred_render.transition_complete.pending) {
    s_deferred_render.transition_complete.pending = false;
    prv_finish_transition();
  }
  if (s_deferred_render.animation.pending) {
    s_deferred_render.animation.pending = false;
    prv_animation_update(s_animation_state.animation, s_deferred_render.animation.progress);
  }
  // Process transition_start before app so that the compositor state is set to
  // AppTransitionPending before compositor_app_render_ready() is called. Otherwise, the app
  // framebuffer may be rendered directly to the display before the transition animation starts.
  if (s_deferred_render.transition_start.pending) {
    s_deferred_render.transition_start.pending = false;
    compositor_transition(s_deferred_render.transition_start.compositor_animation);
  }
  if (s_deferred_render.app.pending) {
    s_deferred_render.app.pending = false;
    compositor_app_render_ready();
  }
  prv_notify_frozen();
}

static void prv_compositor_flush(void) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  // Stop the framebuffer_prepare performance timer. This timer was started when the client
  // first posted the render event to the system.
  compositor_display_update(prv_handle_display_update_complete);
}

PBL_WIRE_USER_CHANNEL_DEFINE(app_will_focus_chan);
PBL_WIRE_USER_CHANNEL_DEFINE(app_did_focus_chan);
PBL_WIRE_CHANNEL_DEFINE(app_render_ready_chan);

static void prv_send_did_focus_event(bool in_focus) {
  pbl_wire_publish(&app_did_focus_chan, (void *)(uintptr_t)in_focus);
}

static bool prv_should_render(void) {
  return !(compositor_display_update_in_progress() || s_framebuffer_frozen);
}

static void prv_release_app_framebuffer(void) {
  // Inform the app that the render is complete and it is safe to write into its framebuffer again.
  s_app_framebuffer_held = false;
  process_manager_call(PebbleTask_App, app_render_finished, nullptr);
}

void compositor_app_render_ready(void) {
  if (!prv_should_render()) {
    s_deferred_render.app.pending = true;
    return;
  }

  if (s_state == CompositorState_AppTransitionPending) {
    // Huzzah, the app sent us the first frame!
    if (s_animation_state.animation) {
      // We have an animation to run, run it.
      s_state = CompositorState_Transitioning;
      animation_schedule(s_animation_state.animation);

      // Don't release the app framebuffer yet, we'll do this once the transition completes. This
      // way the app won't update its frame buffer while we're transitioning to it.
      s_app_framebuffer_held = true;
      return;
    } else {
      // No animation was used, immediately say that the app is now fully focused.
      const ModalProperty properties = modal_manager_get_properties();
      s_state = ((properties & ModalProperty_Exists) && (properties & ModalProperty_Transparent))
                    ? CompositorState_AppAndModal
                    : CompositorState_App;
      prv_send_did_focus_event(true);
    }
  }

  // Draw the app framebuffer if in the App state
  if (s_state == CompositorState_App || s_state == CompositorState_AppAndModal) {
    // compositor_render_app also renders modals if the CompositorState_AppAndModal as that state
    // indicates that there are transparent modals that allow the app framebuffer to show through
    compositor_render_app();
    s_flush_failed = false;
    prv_compositor_flush();
    // The flush dropped the mirror; an app frame copied one to one and sent restores it
    s_app_framebuffer_mirrored = s_app_frame_verbatim && !s_flush_failed;
  }

  // Draw the modal if in the Modal state
  if (s_state == CompositorState_Modal) {
    compositor_render_modal();
    prv_compositor_flush();
  }

  prv_release_app_framebuffer();
}

static void prv_send_app_render_request(void) {
  // A cancelled transition to the app may still hold its framebuffer, and the app can't draw the
  // frame we ask for until it is released
  if (s_app_framebuffer_held) {
    prv_release_app_framebuffer();
  }
  process_manager_call(PebbleTask_App, app_render_request, nullptr);
}

void compositor_modal_render_ready(void) {
  if ((s_state == CompositorState_Transitioning) || !prv_should_render()) {
    // Don't let the modal redraw itself when the redraw loop is being currently driven by an
    // animation or if a display update is in progress.
    return;
  }

  if ((s_state == CompositorState_AppTransitionPending) &&
      (modal_manager_get_properties() & ModalProperty_Transparent)) {
    // Don't render if modals are transparent while the app is not ready yet
    return;
  }

  if (s_state == CompositorState_Modal) {
    compositor_render_modal();
    prv_compositor_flush();
  } else if (s_state == CompositorState_AppAndModal) {
    prv_send_app_render_request();
  }
}

void compositor_transition_render(CompositorTransitionUpdateFunc func, Animation *animation,
                                  const AnimationProgress distance_normalized) {
  if (!prv_should_render()) {
    if (!s_deferred_render.transition_complete.pending) {
      s_deferred_render.animation.pending = true;
      s_deferred_render.animation.progress = distance_normalized;
    }
    return;
  }
  GContext *ctx = system_ui_get_graphics_context();

  // Save the draw state in a static to save stack space
  static GDrawState prev_state;
  prev_state = ctx->draw_state;

  func(ctx, animation, distance_normalized);

  ctx->draw_state = prev_state;

  if (!s_animation_state.impl->skip_modal_render_after_update) {
    compositor_render_modal();
  }

  prv_compositor_flush();
}

static void prv_animation_update(Animation *animation,
                                 const AnimationProgress distance_normalized) {
  PBL_ASSERT_TASK(PebbleTask_Main);
  // Since we might be running this animation update as part of a deferred render, we must
  // update the kernel animation state's .current_animation to point to this animation;
  // otherwise if the animation specified any custom spacial interpolation (e.g. moook), it would
  // be ignored
  AnimationPrivate *animation_private = animation_private_animation_find(animation);
  AnimationState *kernel_animation_state = system_applib_get_animation_state();
  PBL_ASSERTN(animation_private && kernel_animation_state && kernel_animation_state->aux);
  AnimationPrivate *saved_current_animation = kernel_animation_state->aux->current_animation;

  kernel_animation_state->aux->current_animation = animation_private;
  compositor_transition_render(s_animation_state.impl->update, animation, distance_normalized);
  kernel_animation_state->aux->current_animation = saved_current_animation;
}

static void prv_finish_transition(void) {
  const ModalProperty properties = modal_manager_get_properties();
  if (properties & ModalProperty_Exists) {
    s_state = (properties & ModalProperty_Transparent) ? CompositorState_AppAndModal
                                                       : CompositorState_Modal;
    compositor_modal_render_ready();

    // Force the app framebuffer to be released. We hold it during transitions to keep the app
    // framebuffer from changing while it's being animated but now that we're done we want to make
    // sure it's always available to the app. This is only needed when we're finishing to a modal
    // since compositor_app_render_ready will also release the framebuffer.
    prv_release_app_framebuffer();
  } else {
    s_state = CompositorState_App;
    compositor_app_render_ready();
  }

  prv_send_did_focus_event(properties & ModalProperty_Unfocused);
}

static void prv_animation_teardown(Animation *animation) {
  if (s_animation_state.impl->teardown) {
    s_animation_state.impl->teardown(animation);
  }
  s_animation_state = (CompositorTransitionState){};

  s_deferred_render.animation.pending = false;
  if (!prv_should_render()) {
    s_deferred_render.transition_complete.pending = true;
    return;
  }

  prv_finish_transition();
}

void compositor_transition(const CompositorTransition *compositor_animation) {
  // Whatever comes next, its first frame has to be composited in full.
  s_app_framebuffer_mirrored = false;
  s_modal_rect = GRectZero;

  if (s_animation_state.animation != nullptr) {
    PBL_LOG_DBG("Animation <%u> in progress, cancelling",
                (unsigned)(uintptr_t)s_animation_state.animation);

    animation_destroy(s_animation_state.animation);
    s_animation_state = (CompositorTransitionState){};

    s_deferred_render.animation.pending = false;
    s_deferred_render.transition_complete.pending = false;
  }

  if (!prv_should_render() || s_deferred_render.animation.pending) {
    if (s_deferred_render.app.pending) {
      s_deferred_render.app.pending = false;
      prv_release_app_framebuffer();
    }

    s_deferred_render.transition_start.pending = true;
    s_deferred_render.transition_start.compositor_animation = compositor_animation;
    return;
  }

  if (compositor_animation) {
    // Set up our animation state and schedule it

    s_animation_state =
        (CompositorTransitionState){.animation = animation_create(), .impl = compositor_animation};

    static const AnimationImplementation s_compositor_animation_impl = {
      .update = prv_animation_update,
      .teardown = prv_animation_teardown,
    };
    animation_set_implementation(s_animation_state.animation, &s_compositor_animation_impl);

    compositor_animation->init(s_animation_state.animation);
  }

  const ModalProperty properties = modal_manager_get_properties();
  const bool is_modal_existing = (properties & ModalProperty_Exists);
  const bool is_modal_transparent = (properties & ModalProperty_Transparent);
  if (((s_state == CompositorState_Modal) && !is_modal_existing) || is_modal_transparent) {
    // Modal to App or Any to Transparent Modal

    // We can't say for sure whether or not the app framebuffer is in a reasonable state, as the
    // app could be redrawing itself right now. Since we can't query this, instead trigger the
    // app to redraw itself. This way the app will hand in a frame in the very near
    // future, regardless of the app's state.
    prv_send_app_render_request();

    // Now wait for the ready event.
    s_state = CompositorState_AppTransitionPending;

  } else if (is_modal_existing && !is_modal_transparent) {
    // Modal to Modal or App to Modal

    // We can start animating immediately if we're going to a modal window. This is because
    // modal window content is drawn on demand so it's always available.
    if (compositor_animation) {
      s_state = CompositorState_Transitioning;
      animation_schedule(s_animation_state.animation);
    } else {
      prv_finish_transition();
    }

  } else {
    // App to App (also handles Transitioning->App when the previous animation was cancelled)

    // We can't say for sure whether or not the app framebuffer is in a reasonable state, as the
    // app could be redrawing itself right now. Since we can't query this, instead trigger the
    // app to redraw itself. This way the app will hand in a frame in the very near
    // future, regardless of the app's state.
    prv_send_app_render_request();

    // Now wait for the ready event.
    s_state = CompositorState_AppTransitionPending;
  }
}

FrameBuffer *compositor_get_framebuffer(void) {
  return &s_framebuffer;
}

void compositor_app_framebuffer_mirror_invalidate(void) {
  s_app_framebuffer_mirrored = false;
}

GBitmap compositor_get_framebuffer_as_bitmap(void) {
  return framebuffer_get_as_bitmap(&s_framebuffer, &s_framebuffer.size);
}

GBitmap compositor_get_app_framebuffer_as_bitmap(void) {
  // Get the app framebuffer state based on the size it should be to prevent a malicious app from
  // changing it and causing issues.
  GSize app_framebuffer_size;
  app_manager_get_framebuffer_size(&app_framebuffer_size);
  return framebuffer_get_as_bitmap(app_state_get_framebuffer(), &app_framebuffer_size);
}

bool compositor_is_animating(void) {
  return s_state == CompositorState_AppTransitionPending ||
         s_state == CompositorState_Transitioning;
}

void compositor_transition_cancel(void) {
  if (animation_is_scheduled(s_animation_state.animation)) {
    animation_unschedule(s_animation_state.animation);
  }
}

static void prv_compositor_freeze_cb(void *ignored) {
  s_framebuffer_frozen = true;
  prv_notify_frozen();
}

void compositor_freeze(CompositorFrozenCallback callback, void *data) {
  s_frozen_callback = callback;
  s_frozen_callback_data = data;

  main_work_call(prv_compositor_freeze_cb, nullptr);
}

static void prv_compositor_unfreeze_cb(void *ignored) {
  // Run deferred draws
  prv_handle_display_update_complete(true /* success */);
}

void compositor_unfreeze(void) {
  s_framebuffer_frozen = false;

  main_work_call(prv_compositor_unfreeze_cb, nullptr);
}

static bool prv_app_framebuffer_matches_display(void) {
  GSize app_framebuffer_size;
  app_manager_get_framebuffer_size(&app_framebuffer_size);
  return gsize_equal(&app_framebuffer_size, &s_framebuffer.size);
}

uint16_t prv_scale_coordinate(const uint32_t scale_factor, uint16_t val) {
  const uint32_t val_fixed = (uint32_t)val * scale_factor;
  return val_fixed >> 16; // Get integer part
}

#if TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED && defined(CONFIG_SERVICE_TIMELINE)
static TimelinePeekUnsupportedFaceMode prv_get_unsupported_face_mode_for_timeline_peek(void) {
  const TimelinePeekUnsupportedFaceMode mode = timeline_peek_prefs_get_unsupported_face_mode();
  const PebbleProcessMd *app_md = app_manager_get_current_app_md();
  if (mode == TimelinePeekUnsupportedFaceMode_None || !app_md ||
      app_md->process_type != ProcessTypeWatchface) {
    return TimelinePeekUnsupportedFaceMode_None;
  }

  UnobstructedAreaState *unobstructed_state = app_state_get_unobstructed_area_state();
  if (unobstructed_area_service_is_subscribed(unobstructed_state) ||
      unobstructed_area_service_has_requested_area(unobstructed_state)) {
    return TimelinePeekUnsupportedFaceMode_None;
  }

  const int16_t obstruction_y = timeline_peek_get_origin_y();
  return ((obstruction_y > 0) && (obstruction_y < PBL_DISPLAY_HEIGHT))
             ? mode
             : TimelinePeekUnsupportedFaceMode_None;
}
#endif

static AppFrameFit prv_get_app_frame_fit(void) {
  AppFrameFit fit = {.matches_display = prv_app_framebuffer_matches_display()};
#if TIMELINE_PEEK_WATCHFACE_FIT_SUPPORTED && defined(CONFIG_SERVICE_TIMELINE)
  const TimelinePeekUnsupportedFaceMode mode = prv_get_unsupported_face_mode_for_timeline_peek();
  fit.squish_for_peek = (mode == TimelinePeekUnsupportedFaceMode_SquishUp);
  fit.shift_for_peek = (mode == TimelinePeekUnsupportedFaceMode_ShiftUp);
#endif
  return fit;
}

static bool prv_app_frame_fit_is_verbatim(const AppFrameFit *fit) {
  return fit->matches_display && !fit->squish_for_peek && !fit->shift_for_peek;
}

GRect compositor_get_scaled_app_frame(GSize app_size) {
  const GSize display_size = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
#if defined(CONFIG_PLATFORM_EMERY) || defined(CONFIG_PLATFORM_GABBRO)
  // On these two displays apps of the legacy sizes fill the display, as they always have. No
  // other display stretches an app.
  if (gsize_equal(&app_size, &GSize(LEGACY_2X_DISP_COLS, LEGACY_2X_DISP_ROWS)) ||
      gsize_equal(&app_size, &GSize(LEGACY_3X_DISP_COLS, LEGACY_3X_DISP_ROWS))) {
    return (GRect){GPointZero, display_size};
  }
#endif
  if ((app_size.w <= 0) || (app_size.h <= 0)) {
    return (GRect){GPointZero, display_size};
  }
  // As wide as the display, unless that makes it too high
  GSize size = GSize(display_size.w, ((int32_t)app_size.h * display_size.w) / app_size.w);
  if (size.h > display_size.h) {
    size = GSize(((int32_t)app_size.w * display_size.h) / app_size.h, display_size.h);
  }
  return GRect((display_size.w - size.w) / 2, (display_size.h - size.h) / 2, size.w, size.h);
}

void compositor_scaled_app_fb_copy(const GRect update_rect, bool copy_relative_to_origin) {
  compositor_scaled_app_fb_copy_offset(update_rect, copy_relative_to_origin, 0 /* offset_y */);
}

void compositor_scaled_app_fb_copy_offset(const GRect update_rect, bool copy_relative_to_origin,
                                          int16_t offset_y) {
  const AppFrameFit fit = prv_get_app_frame_fit();
  prv_scaled_app_fb_copy(update_rect, copy_relative_to_origin, offset_y, &fit);
}

//! Set the pixels [start_x, end_x) of a row of the system framebuffer to black.
static void prv_fill_row_black(GBitmap *bitmap, int16_t y, int16_t start_x, int16_t end_x) {
  const GBitmapDataRowInfo row_info = gbitmap_get_data_row_info(bitmap, y);
  start_x = PBL_MAX(start_x, row_info.min_x);
  end_x = PBL_MIN(end_x, row_info.max_x + 1);
  if (end_x <= start_x) {
    return;
  }
#if PBL_COLOR
  memset(&row_info.data[start_x], GColorBlack.argb, end_x - start_x);
#else
  for (int16_t x = start_x; x < end_x;) {
    if ((x % 8 == 0) && (end_x - x >= 8)) {
      const int16_t num_bytes = (end_x - x) / 8;
      memset(&row_info.data[x / 8], 0, num_bytes);
      x += num_bytes * 8;
    } else {
      row_info.data[x / 8] &= ~(1 << (x % 8));
      x++;
    }
  }
#endif
}

#if PBL_COLOR && defined(CONFIG_APP_SCALING) && defined(CONFIG_SHELL_PREFS)
static inline uint32_t prv_unpack_rgb222(uint8_t pixel) {
  // Unpack 2-bit R, G, B channels into 10-bit lanes: [R:20..21][G:10..11][B:0..1].
  // Max weighted sum + rounding bias per lane is 3 * 256 + 128 = 896 < 1024.
  return (pixel & 0x03U) | ((uint32_t)(pixel & 0x0CU) << 8) | ((uint32_t)(pixel & 0x30U) << 16);
}

static inline uint8_t prv_bilinear_argb2222(uint8_t p00, uint8_t p10, uint8_t p01, uint8_t p11,
                                            uint32_t fx, uint32_t wy0, uint32_t wy1) {
  if ((((p00 ^ p10) | (p00 ^ p01) | (p00 ^ p11)) & 0x3FU) == 0U) {
    return (uint8_t)(0xC0U | (p00 & 0x3FU));
  }
  const uint32_t wx0 = 16U - fx;
  const uint32_t wx1 = fx;
  const uint32_t sum = prv_unpack_rgb222(p00) * (wx0 * wy0) + prv_unpack_rgb222(p10) * (wx1 * wy0) +
                       prv_unpack_rgb222(p01) * (wx0 * wy1) + prv_unpack_rgb222(p11) * (wx1 * wy1) +
                       ((128U << 20) | (128U << 10) | 128U);
  return (uint8_t)(0xC0U | ((sum >> 8) & 0x03U) | ((sum >> 16) & 0x0CU) | ((sum >> 24) & 0x30U));
}
#endif

static void prv_scaled_app_fb_copy(const GRect update_rect, bool copy_relative_to_origin,
                                   int16_t offset_y, const AppFrameFit *fit) {
  GBitmap src_bitmap = compositor_get_app_framebuffer_as_bitmap();
  GBitmap dst_bitmap = compositor_get_framebuffer_as_bitmap();

  if (prv_app_frame_fit_is_verbatim(fit)) {
    // Where the app framebuffer's origin lands on the display
    GPoint app_origin = copy_relative_to_origin ? GPointZero : update_rect.origin;
    app_origin.y -= offset_y;
    GRect dst_rect = update_rect;
    grect_clip(&dst_rect, &dst_bitmap.bounds);
    GRect src_rect = dst_rect;
    gpoint_sub_eq(&src_rect.origin, app_origin);
    grect_clip(&src_rect, &src_bitmap.bounds);
    if (grect_is_empty(&src_rect)) {
      return;
    }
    GBitmap sub_bitmap;
    gbitmap_init_as_sub_bitmap(&sub_bitmap, &src_bitmap, src_rect);
    bitblt_bitmap_into_bitmap(&dst_bitmap, &sub_bitmap, gpoint_add(src_rect.origin, app_origin),
                              GCompOpAssign, GColorWhite);
    return;
  }

  const int16_t app_width = src_bitmap.bounds.size.w;
  const int16_t app_height = src_bitmap.bounds.size.h;

#if PBL_COLOR && defined(CONFIG_APP_SCALING) && defined(CONFIG_SHELL_PREFS)
  const int16_t disp_width = dst_bitmap.bounds.size.w;
  const int16_t disp_height = dst_bitmap.bounds.size.h;
  // Check if we should use scaling mode for legacy apps
  const LegacyAppRenderMode render_mode = shell_prefs_get_legacy_app_render_mode();
  const bool should_scale_app = (render_mode >= LegacyAppRenderMode_ScalingNearest) ||
                                fit->squish_for_peek ||
                                (fit->shift_for_peek && fit->matches_display);
  if (should_scale_app) {
    const bool bilinear = (render_mode == LegacyAppRenderMode_ScalingBilinear);
    const bool shift_scaled_watchface_for_peek = fit->shift_for_peek && !fit->squish_for_peek;
    // A smaller app keeps its aspect ratio, with black bars beside or above and below it, but
    // for legacy apps on Emery and Gabbro. A watchface the user asked to squish above the peek
    // is stretched.
    const GRect scale_to = fit->squish_for_peek
                               ? GRect(0, 0, disp_width, timeline_peek_get_origin_y())
                               : compositor_get_scaled_app_frame(src_bitmap.bounds.size);

    if (shift_scaled_watchface_for_peek) {
      int16_t first_row = PBL_CLAMP(update_rect.origin.y, 0, PBL_DISPLAY_HEIGHT - 1);
      int16_t last_row =
          PBL_CLAMP(update_rect.origin.y + update_rect.size.h, first_row, PBL_DISPLAY_HEIGHT);
      for (int16_t y = first_row; y < last_row; y++) {
        GBitmapDataRowInfo dst_row_info = gbitmap_get_data_row_info(&dst_bitmap, y);
        const int16_t start_x = PBL_MAX(update_rect.origin.x, dst_row_info.min_x);
        const int16_t end_x =
            PBL_MIN(update_rect.origin.x + update_rect.size.w, dst_row_info.max_x + 1);
        if (end_x > start_x) {
          memset(&dst_row_info.data[start_x], GColorBlack.argb, end_x - start_x);
        }
      }
    }

    // Calculate scaling factors using fixed-point arithmetic (16.16 format)
    // This gives us sub-pixel precision for better scaling
    const uint32_t scale_x = ((uint32_t)app_width << 16) / scale_to.size.w;
    const uint32_t scale_y = ((uint32_t)app_height << 16) / scale_to.size.h;
    const int16_t app_shift_y = timeline_peek_get_origin_y() - disp_height;

    for (int16_t dst_y = 0; dst_y < update_rect.size.h; dst_y++) {
      const int16_t dst_y_offset = dst_y + update_rect.origin.y + offset_y;
      if (dst_y_offset < 0 || dst_y_offset >= disp_height)
        continue;
      if ((fit->squish_for_peek && (dst_y_offset < scale_to.origin.y ||
                                    dst_y_offset >= scale_to.origin.y + scale_to.size.h)) ||
          (shift_scaled_watchface_for_peek && (dst_y_offset >= timeline_peek_get_origin_y()))) {
        continue;
      }

      // The row within scale_to
      int16_t dst_y_coord;
      if (fit->squish_for_peek) {
        dst_y_coord = dst_y_offset - scale_to.origin.y;
      } else {
        if (shift_scaled_watchface_for_peek) {
          dst_y_coord = dst_y_offset - app_shift_y;
          if (dst_y_coord < 0 || dst_y_coord >= disp_height) {
            continue;
          }
        } else {
          dst_y_coord =
              copy_relative_to_origin ? PBL_CLAMP(dst_y_offset, 0, disp_height - 1) : dst_y;
        }
        dst_y_coord -= scale_to.origin.y;
        if (dst_y_coord < 0 || dst_y_coord >= scale_to.size.h) {
          // The bar above or below the app
          prv_fill_row_black(&dst_bitmap, dst_y_offset, update_rect.origin.x,
                             update_rect.origin.x + update_rect.size.w);
          continue;
        }
      }
      const uint32_t src_y_fixed = (uint32_t)dst_y_coord * scale_y;
      const int16_t src_y = src_y_fixed >> 16;

      if (src_y < 0 || src_y >= app_height)
        continue;

      GBitmapDataRowInfo dst_row_info = gbitmap_get_data_row_info(&dst_bitmap, dst_y_offset);
      GBitmapDataRowInfo src_row_info = gbitmap_get_data_row_info(&src_bitmap, src_y);

      // For bilinear, also get the next row (clamped to bounds)
      const int16_t src_y1 = PBL_MIN(src_y + 1, app_height - 1);
      GBitmapDataRowInfo src_row_info_next;
      if (bilinear && src_y1 != src_y) {
        src_row_info_next = gbitmap_get_data_row_info(&src_bitmap, src_y1);
      } else {
        src_row_info_next = src_row_info;
      }

      // Fractional Y weight for bilinear (0-16 range, using 4 bits from fixed-point)
      const uint32_t fy = (src_y_fixed >> 12) & 0xFU;
      const uint32_t wy0 = 16U - fy;
      uint8_t *dst_line = dst_row_info.data;

      int16_t x_start = PBL_MAX(update_rect.origin.x, dst_row_info.min_x);
      int16_t x_end = PBL_MIN((int16_t)(update_rect.origin.x + update_rect.size.w),
                              (int16_t)(dst_row_info.max_x + 1));
      if (fit->squish_for_peek) {
        x_start = PBL_MAX(x_start, scale_to.origin.x);
        x_end = PBL_MIN(x_end, (int16_t)(scale_to.origin.x + scale_to.size.w));
      }
      if (x_start >= x_end) {
        continue;
      }

      const int16_t x_coord_bias = (fit->squish_for_peek || copy_relative_to_origin)
                                       ? scale_to.origin.x
                                       : (int16_t)(update_rect.origin.x + scale_to.origin.x);
      const int16_t x_scale_start = PBL_MAX(x_start, x_coord_bias);
      const int16_t x_scale_end = PBL_MIN(x_end, (int16_t)(x_coord_bias + scale_to.size.w));

      // Fill any side bars outside the scaled app bounds
      if (x_start < x_scale_start) {
        memset(&dst_line[x_start], GColorBlack.argb, x_scale_start - x_start);
      }
      if (x_scale_end < x_end) {
        memset(&dst_line[x_scale_end], GColorBlack.argb, x_end - x_scale_end);
      }
      if (x_scale_start >= x_scale_end) {
        continue;
      }

      const uint8_t *src_data = src_row_info.data;
      const int16_t src_min_x = src_row_info.min_x;
      const int16_t src_max_x = src_row_info.max_x;
      uint32_t src_x_fixed = (uint32_t)(x_scale_start - x_coord_bias) * scale_x;

      if (!bilinear) {
        if (src_min_x == 0 && src_max_x == app_width - 1) {
          for (int16_t x = x_scale_start; x < x_scale_end; x++, src_x_fixed += scale_x) {
            dst_line[x] = src_data[src_x_fixed >> 16];
          }
        } else {
          for (int16_t x = x_scale_start; x < x_scale_end; x++, src_x_fixed += scale_x) {
            const int16_t src_x = src_x_fixed >> 16;
            if (src_x >= src_min_x && src_x <= src_max_x) {
              dst_line[x] = src_data[src_x];
            }
          }
        }
      } else {
        const bool has_next_row = (src_y1 != src_y);
        const uint8_t *src_data_next = has_next_row ? src_row_info_next.data : src_data;
        const int16_t safe_min_x =
            has_next_row ? PBL_MAX(src_min_x, src_row_info_next.min_x) : src_min_x;
        const int16_t safe_max_x = PBL_MIN(
            (int16_t)(app_width - 2),
            (int16_t)((has_next_row ? PBL_MIN(src_max_x, src_row_info_next.max_x) : src_max_x) -
                      1));

        for (int16_t x = x_scale_start; x < x_scale_end; x++, src_x_fixed += scale_x) {
          const int16_t src_x = src_x_fixed >> 16;
          uint8_t p00;
          uint8_t p10;
          uint8_t p01;
          uint8_t p11;

          if (src_x >= safe_min_x && src_x <= safe_max_x) {
            p00 = src_data[src_x];
            p10 = src_data[src_x + 1];
            p01 = src_data_next[src_x];
            p11 = src_data_next[src_x + 1];
          } else {
            if (src_x < src_min_x || src_x > src_max_x) {
              continue;
            }
            const int16_t src_x1 = PBL_MIN(src_x + 1, app_width - 1);
            p00 = src_data[src_x];
            p10 = (src_x1 <= src_max_x) ? src_data[src_x1] : p00;
            p01 = (has_next_row && src_x >= src_row_info_next.min_x &&
                   src_x <= src_row_info_next.max_x)
                      ? src_row_info_next.data[src_x]
                      : p00;
            p11 = (has_next_row && src_x1 >= src_row_info_next.min_x &&
                   src_x1 <= src_row_info_next.max_x)
                      ? src_row_info_next.data[src_x1]
                      : p10;
          }

          const uint32_t fx = (src_x_fixed >> 12) & 0xFU;
          dst_line[x] = prv_bilinear_argb2222(p00, p10, p01, p11, fx, wy0, fy);
        }
      }
    }
  } else if (fit->shift_for_peek) {
    const int16_t app_offset_x = (disp_width - app_width) / 2;
    const int16_t app_offset_y = timeline_peek_get_origin_y() - app_height;
    const GRect shifted_region = GRect(app_offset_x, app_offset_y, app_width, app_height);
    const GRect unobstructed_region = GRect(0, 0, disp_width, timeline_peek_get_origin_y());

    int16_t first_row = PBL_CLAMP(update_rect.origin.y, 0, PBL_DISPLAY_HEIGHT - 1);
    int16_t last_row =
        PBL_CLAMP(update_rect.origin.y + update_rect.size.h, first_row, PBL_DISPLAY_HEIGHT);
    for (int16_t y = first_row; y < last_row; y++) {
      GBitmapDataRowInfo dst_row_info = gbitmap_get_data_row_info(&dst_bitmap, y);
      const int16_t start_x = PBL_MAX(update_rect.origin.x, dst_row_info.min_x);
      const int16_t end_x =
          PBL_MIN(update_rect.origin.x + update_rect.size.w, dst_row_info.max_x + 1);
      if (end_x > start_x) {
        memset(&dst_row_info.data[start_x], GColorBlack.argb, end_x - start_x);
      }
    }

    GRect clipped_update_region = update_rect;
    grect_clip(&clipped_update_region, &unobstructed_region);
    grect_clip(&clipped_update_region, &shifted_region);
    if (clipped_update_region.size.w > 0 && clipped_update_region.size.h > 0) {
      GBitmap sub_bitmap;
      const GRect src_rect = GRect(clipped_update_region.origin.x - app_offset_x,
                                   clipped_update_region.origin.y - app_offset_y + offset_y,
                                   clipped_update_region.size.w, clipped_update_region.size.h);
      gbitmap_init_as_sub_bitmap(&sub_bitmap, &src_bitmap, src_rect);
      bitblt_bitmap_into_bitmap(&dst_bitmap, &sub_bitmap, clipped_update_region.origin,
                                GCompOpAssign, GColorWhite);
    }
  } else
#endif
  {
    // Bezel mode: centered in a black bezel. The app is as wide or as high as the display when
    // only the other direction is smaller.
    const int16_t bezel_width = (PBL_DISPLAY_WIDTH - app_width) / 2;
    const int16_t bezel_height = (PBL_DISPLAY_HEIGHT - app_height) / 2;
    const int16_t app_peek_offset_y = timeline_peek_get_origin_y() - app_height;
    const int16_t app_offset_y = PBL_CLAMP(app_peek_offset_y, 0, bezel_height);
    PBL_ASSERTN((bezel_width >= 0) && (bezel_height >= 0));

    // set the entire region to be updated to black
    int16_t first_row = PBL_CLAMP(update_rect.origin.y, 0, PBL_DISPLAY_HEIGHT - 1);
    int16_t last_row =
        PBL_CLAMP(update_rect.origin.y + update_rect.size.h, first_row, PBL_DISPLAY_HEIGHT);
    for (int16_t y = first_row; y < last_row; y++) {
      prv_fill_row_black(&dst_bitmap, y, update_rect.origin.x,
                         update_rect.origin.x + update_rect.size.w);
    }

    // bitblt the region of the app framebuffer into the display framebuffer
    GPoint dst_offset;
    GRect src_rect;

    if (copy_relative_to_origin) {
      GRect centered_region = GRect(bezel_width, app_offset_y, app_width, app_height);
      GRect clipped_update_region = update_rect;
      grect_clip(&clipped_update_region, &centered_region);

      src_rect = GRect(clipped_update_region.origin.x - bezel_width,
                       clipped_update_region.origin.y - app_offset_y + offset_y,
                       clipped_update_region.size.w, clipped_update_region.size.h);
      dst_offset = clipped_update_region.origin;
    } else {
      src_rect =
          GRect(0, offset_y, update_rect.size.w - bezel_width, update_rect.size.h - app_offset_y);
      dst_offset = GPoint(bezel_width + update_rect.origin.x, app_offset_y + update_rect.origin.y);
    }

    if (src_rect.size.w > 0 && src_rect.size.h > 0) {
      GBitmap sub_bitmap;
      gbitmap_init_as_sub_bitmap(&sub_bitmap, &src_bitmap, src_rect);
      bitblt_bitmap_into_bitmap(&dst_bitmap, &sub_bitmap, dst_offset, GCompOpAssign, GColorWhite);
    }
  }
}

static void prv_app_render_ready(void *data) {
  compositor_app_render_ready();
  pbl_wire_publish(&app_render_ready_chan, nullptr);
}

void compositor_queue_app_render_ready(void) {
  main_queue_call_from_process(prv_app_render_ready, nullptr);
}

PBL_SYSCALL(void, sys_compositor_app_render_ready) {
  if (pebble_task_get_current() != PebbleTask_App) {
    pbl_syscall_fail();
  }
  compositor_queue_app_render_ready();
}
