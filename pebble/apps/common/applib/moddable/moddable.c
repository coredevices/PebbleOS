/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-FileCopyrightText: 2025-2026 Moddable Tech, Inc. */
/* SPDX-License-Identifier: Apache-2.0 */
#include <stddef.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_logging.h>
#include <pebble/applib/moddable/moddable.h>
#include <pebble/applib/moddable/moddable_syscalls.h>
#include <pebble/syscalls.h>

#ifdef CONFIG_MODDABLE_XS
#include <string.h>

#include <moddableAppState.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <xsHost.h>
#include <xsHosts.h>
#include <xsffi.h>
#include <xsmc.h>

//! @file moddable.c
//!
//! All of this runs in the app, without privilege: what it needs from the kernel goes through
//! syscalls.

static void prv_show_fatal_error(const char *message) {
  // The text can be in flash, which syscalls do not accept
  char text[MODDABLE_FATAL_ERROR_MAX_LEN + 1];
  strncpy(text, message, sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  sys_moddable_show_fatal_error(text);
}

static void prv_delete_machine(void) {
  ModdablePebbleAppState state = (ModdablePebbleAppState)app_state_get_js_memory_api_context();

  if (state->the)
    xsDeleteMachine(state->the);

  if (state->abortReason)
    c_free(state->abortReason);

  extern void modTimerExit(void);
  modTimerExit();

  app_state_set_js_memory_api_context(nullptr);
  app_free(state);
}

// Minimum recordSize for the original struct (without flags field)
#define kModdableCreationRecordMinSize offsetof(ModdableCreationRecord, flags)
#define kModdableCreationRecordFlagsSize \
  (offsetof(ModdableCreationRecord, flags) + sizeof(((ModdableCreationRecord *)0)->flags))
#define kModdableCreationRecordFFISize \
  (offsetof(ModdableCreationRecord, fxBuildFFI) + sizeof(((ModdableCreationRecord *)0)->fxBuildFFI))

void moddable_createMachine(ModdableCreationRecord *cr) {
  if (app_state_get_js_memory_api_context() != nullptr) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "XS machine already running");
    return;
  }

  const uint32_t record_size = cr ? cr->recordSize : 0;
  uint32_t flags = 0;

  ModdablePebbleAppState state = app_zalloc_check(sizeof(ModdablePebbleAppStateRecord));
  app_state_set_js_memory_api_context((void *)state);

  // Read flags if the record is large enough to include them
  if (cr) {
    if (record_size < kModdableCreationRecordMinSize) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "invalid recordSize");
      prv_delete_machine();
      return;
    }

    if (record_size >= kModdableCreationRecordFlagsSize)
      flags = cr->flags;
  }

  // Don't log instrumentation if nobody is listening to APP_LOG over BT
  if (!sys_moddable_is_log_enabled())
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
        prv_delete_machine();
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
        int available = creation.staticSize - (creation.stackCount * sizeof(xsSlot));
        creation.initialHeapCount = (available >> 1) / sizeof(xsSlot);
        creation.initialChunkSize = available >> 1;
        creation.staticSize = 0;
      }
    }
  }

  xsMachine *the = modCloneMachine(&creation, nullptr);
  if (nullptr == the) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "failed to allocate XS machine");
    prv_delete_machine();
    return;
  }

  state->the = the;
  state->fxBuildFFI = fxBuildFFI;

  app_timer_register(1, (AppTimerCallback)modRunMachineSetup, the);

  xsBeginHostExit(the);
  app_event_loop();
  xsEndHostExit(the);

  int exitStatus = the->exitStatus;
  char *abortReason = state->abortReason;
  state->abortReason = nullptr;
  prv_delete_machine();

  if ((xsNormalExit != exitStatus) && (xsDebuggerExit != exitStatus)) {
    prv_show_fatal_error(abortReason ? abortReason : fxAbortString(exitStatus));
    if (abortReason)
      c_free(abortReason);

    // The error is shown above what runs next: the default watchface, once the kernel closes this
    // one, or what the app exits to.
    if (sys_app_is_watchface())
      app_event_loop();
  }
}

#else

void moddable_createMachine(ModdableCreationRecord *cr) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "Moddable XS not supported in this build");
}
#endif
