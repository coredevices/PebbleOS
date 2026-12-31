/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-FileCopyrightText: 2025-2026 Moddable Tech, Inc. */
/* SPDX-License-Identifier: Apache-2.0 */
#include <stddef.h>

#include <pbl/kernel/syscall.h>
#include <pbl/pp/endpoint.h>

#include <logging/logging_private.h>
#include <pebble/applib/app.h>
#include <pebble/applib/app_logging.h>
#include <pebble/applib/moddable/moddable.h>
#include <pebble/applib/moddable/moddable_private.h>
#include <pebble/applib/moddable/moddable_xip.h>
#include <pebble/services/evented_timer.h>
#include <pebble/syscalls.h>
#include <pebble/ui/dialogs/expandable_dialog.h>

#ifdef CONFIG_MODDABLE_XS
#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/util/math.h>

#include <moddableAppState.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/core/event_loop.h>
#include <pebble/graphics/draw/graphics.h>
#include <pebble/graphics/text/text.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/ui/app_window_stack.h>
#include <pebble/ui/modals/modal_manager.h>
#include <xsHost.h>
#include <xsHosts.h>
#include <xsffi.h>
#include <xsmc.h>

void xsbug_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *msg, size_t length);

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_XSBUG, xsbug_protocol_msg_callback);

static ExpandableDialog *prv_create_fatal_dialog(const char *message) {
  ExpandableDialog *dialog = expandable_dialog_create("");
  Dialog *base_dialog = expandable_dialog_get_dialog(dialog);
  expandable_dialog_set_header(dialog, "Alloy: Fatal Error");
  dialog_set_text(base_dialog, message);
  dialog_set_icon(base_dialog, RESOURCE_ID_GENERIC_WARNING_SMALL);
  dialog_set_fullscreen(base_dialog, true);
  expandable_dialog_show_action_bar(dialog, false);
  return dialog;
}

static void prv_watchface_fatal_error(void *data) {
  ExpandableDialog *dialog = prv_create_fatal_dialog(data);
  pbl_free(data);
  // Keep the warning above the safe watchface until it is dismissed.
  expandable_dialog_push(dialog, modal_manager_get_window_stack(ModalPriorityAlert));
  watchface_set_default_install_id(INSTALL_ID_INVALID);
  watchface_launch_default(nullptr);
}

#ifdef CONFIG_MODDABLE_XIP
static uint8_t s_loading_percent;
static Window *s_loading_window;
static LayerUpdateProc s_loading_prev_update_proc;
static EventedTimerID s_loading_timer = EVENTED_TIMER_INVALID_ID;
static uint8_t s_loading_stage;
static uint8_t s_loading_retries;

static void prv_loading_update_proc(Layer *layer, GContext *ctx) {
  const GRect bounds = layer->bounds;
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, &bounds);

  const int16_t bar_w = PBL_MIN((int16_t)(bounds.size.w - 48), (int16_t)220);
  const int16_t bar_h = 12;
  const int16_t bar_x = (bounds.size.w - bar_w) / 2;
  const int16_t bar_y = (bounds.size.h - bar_h) / 2;

  const PebbleProcessMd *md = app_manager_get_current_app_md();
  const char *name = md ? process_metadata_get_name(md) : nullptr;
  const char *title = (name && name[0] != '\0') ? name : "Loading";

  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(12, bar_y - 38, bounds.size.w - 24, 30),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);

  if (bar_w > 8) {
    const GRect outer = GRect(bar_x, bar_y, bar_w, bar_h);
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_draw_round_rect(ctx, &outer, 4);

    const int16_t inner_w = ((bar_w - 4) * s_loading_percent) / 100;
    if (inner_w > 0) {
      const GRect fill = GRect(bar_x + 2, bar_y + 2, inner_w, bar_h - 4);
      graphics_context_set_fill_color(ctx, GColorBlack);
      graphics_fill_round_rect(ctx, &fill, 2, GCornersAll);
    }
  }

  graphics_draw_text(ctx, "Loading...", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(12, bar_y + bar_h + 8, bounds.size.w - 24, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
}

static void prv_loading_detach(void) {
  if (s_loading_timer != EVENTED_TIMER_INVALID_ID) {
    evented_timer_cancel(s_loading_timer);
    s_loading_timer = EVENTED_TIMER_INVALID_ID;
  }
  if (s_loading_window != nullptr) {
    if (app_window_stack_contains_window(s_loading_window)) {
      Layer *root = window_get_root_layer(s_loading_window);
      if (root->update_proc == prv_loading_update_proc) {
        // Restore without marking dirty so the last rendered frame stays visible until the app
        // draws.
        root->update_proc = s_loading_prev_update_proc;
      }
    }
    s_loading_window = nullptr;
    s_loading_prev_update_proc = nullptr;
  }
}

static bool prv_loading_show(uint8_t percent, bool attach) {
  WindowStack *stack = app_state_get_window_stack();
  Window *window = app_window_stack_get_top_window();
  if (window == nullptr || !window->on_screen || window_stack_is_animating(stack)) {
    return false;
  }
  Layer *root = window_get_root_layer(window);
  if (attach) {
    const bool is_default_proc =
        (root->update_proc == nullptr || root->update_proc == window_do_layer_update_proc);
    if (!is_default_proc || root->first_child != nullptr) {
      return false;
    }
    s_loading_window = window;
    s_loading_prev_update_proc = root->update_proc;
    root->update_proc = prv_loading_update_proc;
  }
  if (window != s_loading_window || root->update_proc != prv_loading_update_proc) {
    return false;
  }
  if (*app_state_get_framebuffer_render_pending()) {
    return false;
  }
  s_loading_percent = PBL_MIN(percent, (uint8_t)100);
  window_render(window, app_state_get_graphics_context());
  *app_state_get_framebuffer_render_pending() = true;
  compositor_queue_app_render_ready();
  return true;
}

static void prv_run_machine_setup(void *data) {
  s_loading_timer = EVENTED_TIMER_INVALID_ID;
  if (s_loading_window != nullptr && s_loading_retries < 20U) {
    if (*app_state_get_framebuffer_render_pending()) {
      s_loading_retries++;
      s_loading_timer = evented_timer_register(20, false, prv_run_machine_setup, data);
      return;
    }
    if (s_loading_stage == 0U) {
      s_loading_stage = 1U;
      if (prv_loading_show(65, false)) {
        s_loading_timer = evented_timer_register(10, false, prv_run_machine_setup, data);
        return;
      }
    }
  }
  prv_loading_detach();
  modRunMachineSetup(data);
}
#endif

void moddable_cleanup(void) {
#ifdef CONFIG_MODDABLE_XIP
  prv_loading_detach();
#endif
  ModdablePebbleAppState state = (ModdablePebbleAppState)app_state_get_js_memory_api_context();
  if (!state) {
    return;
  }

  if (state->the)
    xsDeleteMachine(state->the);

  if (state->abortReason)
    c_free(state->abortReason);

  extern void modTimerExit(void);
  modTimerExit();

  while (state->debugFragments) {
    DebugFragment f = state->debugFragments;
    state->debugFragments = f->next;
    pbl_free(f);
  }

  app_state_set_js_memory_api_context(nullptr);
  app_free(state);
}

typedef struct {
  txBuildFFI build_ffi;
  txMachine *the;
  txAPI *api;
} BuildFFICall;

static txBuildFFI s_app_build_ffi;

static void prv_build_ffi_unprivileged_cb(void *data) {
  BuildFFICall *call = data;
  call->build_ffi(call->the, call->api);
}

static void prv_build_ffi(txMachine *the, txAPI *api) {
  BuildFFICall call = {
    .build_ffi = s_app_build_ffi,
    .the = the,
    .api = api,
  };
  pbl_user_call(prv_build_ffi_unprivileged_cb, &call);
}

// Minimum recordSize for the original struct (without flags field)
#define kModdableCreationRecordMinSize offsetof(ModdableCreationRecord, flags)
#define kModdableCreationRecordFlagsSize \
  (offsetof(ModdableCreationRecord, flags) + sizeof(((ModdableCreationRecord *)0)->flags))
#define kModdableCreationRecordFFISize \
  (offsetof(ModdableCreationRecord, fxBuildFFI) + sizeof(((ModdableCreationRecord *)0)->fxBuildFFI))

void moddable_create_machine(const ModdableCreationRecord *cr, uint32_t record_size) {
#ifdef CONFIG_MODDABLE_XIP
  if (!moddable_xip_is_valid()) {
    static const char k_missing_msg[] =
        "Alloy runtime missing. Reinstall this firmware with its resources, then restart.";
    APP_LOG(APP_LOG_LEVEL_ERROR, "Alloy runtime unavailable; reinstall the matching firmware");
    if (sys_app_is_watchface()) {
      char *warning = pbl_strdup_check(k_missing_msg);
      main_work_call(prv_watchface_fatal_error, warning);
      app_event_loop();
      return;
    }
    ExpandableDialog *dialog = prv_create_fatal_dialog(k_missing_msg);
    app_expandable_dialog_push(dialog);
    app_event_loop();
    return;
  }
#endif

  uint32_t flags = 0;

  ModdablePebbleAppState state = app_zalloc_check(sizeof(ModdablePebbleAppStateRecord));
  state->eventedTimer = EVENTED_TIMER_INVALID_ID;
  app_state_set_js_memory_api_context((void *)state);

  // Read flags if the record is large enough to include them
  if (cr) {
    if (record_size < kModdableCreationRecordMinSize) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "invalid recordSize");
      return;
    }

    if (record_size >= kModdableCreationRecordFlagsSize)
      flags = cr->flags;
  }

  // Don't log instrumentation if nobody is listening to APP_LOG over BT
  if (!app_log_is_bt_enabled())
    flags &= ~(kModdableCreationFlagLogInstrumentation | kModdableCreationFlagDebug);

  state->creationFlags = flags;

  void *fxBuildFFI = nullptr;
  xsCreation *defaultCreation;
  extern void *xsPreparationAndCreation(xsCreation * *creation);
  (void)xsPreparationAndCreation(&defaultCreation);
  struct xsCreationRecord creation = *defaultCreation;
  if (nullptr != cr) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "evaluating creation record");
    uint32_t stack = (cr->stack + 3) & ~3, slot = (cr->slot + 3) & ~3, chunk = (cr->chunk + 3) & ~3;
    if (stack || slot || chunk) {
      if (!stack || !slot || !chunk) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "invalid ModdableCreationRecord");
        return;
      }

      creation.stackCount = stack / sizeof(xsSlot);
      creation.initialHeapCount = slot / sizeof(xsSlot);
      creation.initialChunkSize = chunk;
      if ((stack + slot + chunk) <= (uint32_t)creation.staticSize)
        creation.staticSize = stack + slot + chunk;
      else {
        creation.incrementalChunkSize = 0;
        creation.incrementalHeapCount = 0;
        creation.staticSize = 0;
      }
    }

    if (record_size >= kModdableCreationRecordFFISize) {
      fxBuildFFI = cr->fxBuildFFI;

      if (fxBuildFFI && creation.staticSize) {
        creation.staticSize = 0;
      }
    }
  }

#ifdef CONFIG_MODDABLE_XIP
  // Render initial loading frame before measuring/reserving kernel heap so system font
  // caching happens upfront and never competes with kKernelHeapScratch.
  s_loading_stage = 0U;
  s_loading_retries = 0U;
  (void)prv_loading_show(20, true);
#endif

  // Reserve kernel heap headroom so Moddable's modCloneMachine() (which borrows up to
  // min(32 KiB, max_free) from pbl_malloc_heap()) leaves room for system services
  // (notifications, BLE, voice) while still keeping scratch room during VM creation.
  // When fxBuildFFI is present, unprivileged user FFI code dereferences txSlot handles
  // (toStringHandle / toArrayBufferHandle), so keep XS slots out of privileged kernel RAM.
  enum {
    kKernelHeapReserve = 8U * 1024U,
    kKernelHeapScratch = 1U * 1024U,
    kMaxKernelReserves = 4U,
  };
  unsigned int k_used = 0U, k_free = 0U, k_max_free = 0U;
  void *kernel_reserves[kMaxKernelReserves] = {};
  size_t kernel_reserve_count = 0U;
  if (fxBuildFFI != nullptr) {
    // Enforce a 4 KiB floor on FFI stack/slot sizes so ffi_limit stays strictly below both
    // while leaving >= 4 KiB of kernel heap headroom for concurrent system services.
    // ponytail: temporary pbl_malloc reserve until upstream Moddable xsHosts.c accepts a
    // no-kernel-borrow flag (can still race if >4 fragments or concurrent pbl_free occurs).
    const size_t min_ffi_slots = (4U * 1024U) / sizeof(xsSlot);
    if ((size_t)creation.stackCount < min_ffi_slots) {
      creation.stackCount = min_ffi_slots;
    }
    if ((size_t)creation.initialHeapCount < min_ffi_slots) {
      creation.initialHeapCount = min_ffi_slots;
    }
    const size_t ffi_stack_bytes = (size_t)creation.stackCount * sizeof(xsSlot);
    const size_t ffi_slot_bytes = (size_t)creation.initialHeapCount * sizeof(xsSlot);
    const size_t ffi_limit =
        PBL_MIN((size_t)kKernelHeapReserve, PBL_MIN(ffi_stack_bytes, ffi_slot_bytes) - 1U);
    while (kernel_reserve_count < kMaxKernelReserves) {
      pbl_heap_stats(pbl_malloc_heap(), &k_used, &k_free, &k_max_free);
      if (k_max_free <= ffi_limit) {
        break;
      }
      void *block = pbl_malloc(k_max_free - ffi_limit);
      if (block == nullptr) {
        break;
      }
      kernel_reserves[kernel_reserve_count++] = block;
    }
  } else {
    for (int attempt = 0; attempt < 3; ++attempt) {
      pbl_heap_stats(pbl_malloc_heap(), &k_used, &k_free, &k_max_free);
      if (k_max_free <= kKernelHeapScratch) {
        break;
      }
      size_t reserve_size = PBL_MIN((size_t)kKernelHeapReserve, k_max_free - kKernelHeapScratch);
      void *block = pbl_malloc(reserve_size);
      if (block != nullptr) {
        kernel_reserves[kernel_reserve_count++] = block;
        break;
      }
    }
  }
  pbl_heap_stats(pbl_malloc_heap(), &k_used, &k_free, &k_max_free);
  const size_t k_budget = PBL_MIN((size_t)(32U * 1024U), k_max_free);
  const size_t stack_bytes = (size_t)creation.stackCount * sizeof(xsSlot);
  const size_t k_slot_overhead = 256U;
  const size_t k_slot_budget =
      (k_budget > stack_bytes + k_slot_overhead) ? (k_budget - stack_bytes - k_slot_overhead) : 0U;
  if (creation.staticSize > 0 && (size_t)creation.staticSize > k_budget) {
    // Split stack/slots/chunks across kernel and app heaps instead of forcing one
    // large staticSize block into app_heap. Keep incremental* intact for growth.
    creation.staticSize = 0;
    if (fxBuildFFI == nullptr &&
        k_slot_budget > (size_t)creation.initialHeapCount * sizeof(xsSlot)) {
      creation.initialHeapCount = k_slot_budget / sizeof(xsSlot);
    }
  } else if (fxBuildFFI == nullptr && creation.staticSize == 0 && k_slot_budget >= 4U * 1024U &&
             (size_t)creation.initialHeapCount * sizeof(xsSlot) > k_slot_budget) {
    // Place the initial slot pool in kernel heap and allow incremental growth in
    // app heap rather than spilling the entire slot pool into tight app RAM.
    creation.initialHeapCount = k_slot_budget / sizeof(xsSlot);
    if (creation.incrementalHeapCount == 0) {
      creation.incrementalHeapCount = defaultCreation->incrementalHeapCount;
    }
  }

  xsMachine *the = modCloneMachine(&creation, nullptr);
  for (size_t i = 0U; i < kernel_reserve_count; ++i) {
    pbl_free(kernel_reserves[i]);
  }
  if (nullptr == the) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "failed to allocate XS machine");
    moddable_cleanup();
    return;
  }

  state->the = the;
  s_app_build_ffi = (txBuildFFI)fxBuildFFI;
  state->fxBuildFFI = fxBuildFFI ? (void *)prv_build_ffi : nullptr;

#ifdef CONFIG_MODDABLE_XIP
  s_loading_timer = evented_timer_register(1, false, prv_run_machine_setup, the);
#else
  evented_timer_register(1, false, (EventedTimerCallback)modRunMachineSetup, the);
#endif

  xsBeginHostExit(the);
  app_event_loop();
  xsEndHostExit(the);

  int exitStatus = the->exitStatus;
  char *abortReason = state->abortReason;
  state->abortReason = nullptr;
  moddable_cleanup();

  if ((xsNormalExit != exitStatus) && (xsDebuggerExit != exitStatus)) {
    const char *message = abortReason ? abortReason : fxAbortString(exitStatus);
    if (sys_app_is_watchface()) {
      char *warning = pbl_strdup_check(message);
      if (abortReason)
        c_free(abortReason);
      main_work_call(prv_watchface_fatal_error, warning);
      app_event_loop();
      return;
    }

    ExpandableDialog *dialog = prv_create_fatal_dialog(message);
    if (abortReason)
      c_free(abortReason);

    app_expandable_dialog_push(dialog);

    app_event_loop();
  }
}

PBL_SYSCALL(void, moddable_createMachine, (VAL, ModdableCreationRecord *, cr)) {
  uint32_t record_size = 0;

  if (from_user) {
    const PebbleProcessMd *md = app_manager_get_current_app_md();
    if (pebble_task_get_current() != PebbleTask_App || md == nullptr || !md->is_moddable_app ||
        app_state_get_js_memory_api_context() != nullptr) {
      pbl_syscall_fail();
    }
  }

  if (cr) {
    if (from_user) {
      pbl_syscall_verify_user(cr, sizeof(cr->recordSize));
    }
    record_size = cr->recordSize;
    if (from_user && record_size >= offsetof(ModdableCreationRecord, flags)) {
      pbl_syscall_verify_user(cr, record_size);
    }
  }

  moddable_create_machine(cr, record_size);
}

#else

PBL_SYSCALL(void, moddable_createMachine, (VAL, ModdableCreationRecord *, cr)) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "Moddable XS not supported in this build");
}
#endif
