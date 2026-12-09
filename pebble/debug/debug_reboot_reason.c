/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "debug.h"

#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/coredump/coredump.h>
#include <pbl/drivers/reboot_mode.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <kernel/event_loop.h>
#include <popups/crashed_ui.h>
#include <system/reboot_reason.h>

static RebootReasonCode s_last_reboot_reason_code = RebootReasonCode_Unknown;
RebootReasonCode reboot_reason_get_last_reboot_reason(void) {
  return s_last_reboot_reason_code;
}

static void prv_collect_reboot_reason(void) {
  static bool s_counted;

  PBL_ANALYTICS_SET_UNSIGNED(last_reboot_reason, s_last_reboot_reason_code);

  if (!s_counted) {
    s_counted = true;
    if (s_last_reboot_reason_code >= RebootReasonCode_Watchdog) {
      PBL_ANALYTICS_ADD(unexpected_reboot_count, 1);
    }
  }
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_reboot_reason);

#ifdef CONFIG_REBOOT_MODE
static RebootReasonCode prv_code_of_reboot_mode(void) {
  static const struct {
    const char *mode;
    RebootReasonCode code;
  } s_modes[] = {
    {"recovery", RebootReasonCode_PrfReset},
    {"update", RebootReasonCode_SoftwareUpdate},
    {"factory-reset", RebootReasonCode_FactoryResetReset},
  };
  const char *mode;

  if ((pbl_reboot_mode_get(REBOOT_MODE, &mode) != 0) || (mode == nullptr)) {
    return RebootReasonCode_Unknown;
  }

  PBL_LOG_DBG("Reboot mode: %s", mode);
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_modes); i++) {
    if (strcmp(s_modes[i].mode, mode) == 0) {
      return s_modes[i].code;
    }
  }

  return RebootReasonCode_Unknown;
}
#endif

void debug_reboot_reason_print(pbl_reset_cause_t reset_causes) {
  RebootReason reason;
  reboot_reason_get(&reason);
#ifdef CONFIG_REBOOT_MODE
  // The command of a restart that recorded no reason
  if (reason.code == RebootReasonCode_Unknown) {
    reason.code = prv_code_of_reboot_mode();
  }
#endif
  // The hardware watchdog reset the system before software could record why
  if (reason.code == RebootReasonCode_Unknown && (reset_causes & PBL_RESET_CAUSE_WATCHDOG) != 0U) {
    reason = (RebootReason){.code = RebootReasonCode_Watchdog};
  }
  s_last_reboot_reason_code = reason.code;

  // We're out of flash space, scrape a few bytes back!
  static const char *rebooted_due_to = " rebooted due to ";

  const char *restarted_safely_string = "Safely";
  if (!reason.restarted_safely) {
    restarted_safely_string = "Dangerously";
  }

  // Leave this NULL to do your own printing.
  const char *reason_string = nullptr;
  switch (reason.code) {
    // Normal stuff
    case RebootReasonCode_Unknown:
      reason_string = "We don't know why we %s rebooted.";
      break;
    case RebootReasonCode_LowBattery:
      reason_string = "%s%sLowBattery";
      break;
    case RebootReasonCode_SoftwareUpdate:
      reason_string = "%s%sSoftwareUpdate";
      break;
    case RebootReasonCode_ResetButtonsHeld:
      // Since we forced the reset, it isn't unexpected
      reason_string = "%s%sResetButtonsHeld";
      break;
    case RebootReasonCode_ShutdownMenuItem:
      reason_string = "%s%sShutdownMenuItem";
      break;
    case RebootReasonCode_FactoryResetReset:
      reason_string = "%s%sFactoryResetReset";
      break;
    case RebootReasonCode_FactoryResetShutdown:
      reason_string = "%s%sFactoryResetShutdown";
      break;
    case RebootReasonCode_MfgShutdown:
      reason_string = "%s%sMfgShutdown";
      break;
    case RebootReasonCode_Serial:
      reason_string = "%s%sSerial";
      break;
    case RebootReasonCode_RemoteReset:
      reason_string = "%s%sa Remote Reset";
      break;
    case RebootReasonCode_ForcedCoreDump:
      reason_string = "%s%sa Forced Coredump";
      break;
    case RebootReasonCode_PrfIdle:
      reason_string = "%s%sIdle PRF";
      break;
    case RebootReasonCode_PrfReset:
      reason_string = "%s%sPrfReset";
      break;
    case RebootReasonCode_PrfResetButtonsHeld:
      reason_string = "%s%sPrfResetButtonsHeld";
      break;
    // Error occurred
    case RebootReasonCode_Assert:
      reason_string = "%s%sAssert: LR %#" PRIxPTR;
      break;
    case RebootReasonCode_HardFault:
      reason_string = "%s%sHardFault: LR %#" PRIxPTR;
      break;
    case RebootReasonCode_LauncherPanic:
      reason_string = "%s%sLauncherPanic: code 0x%" PRIx32;
      break;
    case RebootReasonCode_ClockFailure:
      reason_string = "%s%sClock Failure";
      break;
    case RebootReasonCode_WorkerHardFault:
      reason_string = "%s%sWorker HardFault";
      break;
    case RebootReasonCode_OutOfMemory:
      reason_string = "%s%sOOM";
      break;
    case RebootReasonCode_BtCoredump:
      reason_string = "%s%sBT Coredump";
      break;
    case RebootReasonCode_CoreDump:
      reason_string = "%s%sCoredump";
      break;
    case RebootReasonCode_CoreDumpEntryFailed:
      reason_string = "%s%sCoredump Entry Failed";
      break;
    default:
      reason_string = "%s%sUnrecognized Reason";
      break;
    // Error occurred
    case RebootReasonCode_Watchdog:
      PBL_LOG_WRN("%s%sWatchdog: channels fed 0x%" PRIx8 ", active 0x%" PRIx8,
                  restarted_safely_string, rebooted_due_to, reason.data8[0], reason.data8[1]);

      if (reason.watchdog.stuck_task_pc != 0) {
        PBL_LOG_WRN("Stuck task PC: 0x%" PRIx32 ", LR: 0x%" PRIx32, reason.watchdog.stuck_task_pc,
                    reason.watchdog.stuck_task_lr);

        if (reason.watchdog.stuck_task_callback) {
          PBL_LOG_WRN("Stuck callback: 0x%" PRIx32, reason.watchdog.stuck_task_callback);
        }
      }
      break;
    case RebootReasonCode_StackOverflow: {
      PebbleTask task = (PebbleTask)reason.data8[0];
      PBL_LOG_WRN("%s%sStackOverflow: Task #%d", restarted_safely_string, rebooted_due_to, task);
      break;
    }
    case RebootReasonCode_EventQueueFull:
      PBL_LOG_WRN("%s%sEvent Queue Full", restarted_safely_string, rebooted_due_to);
      PBL_LOG_WRN("LR: 0x%" PRIx32 " Current: 0x%" PRIx32 " Dropped: 0x%" PRIx32,
                  reason.event_queue.push_lr, reason.event_queue.current_event,
                  reason.event_queue.dropped_event);
      break;
  }
  // Generic reason string
  if (reason_string) {
    pbl_log(LOG_LEVEL_WARNING, __FILE__, __LINE__, reason_string, restarted_safely_string,
            rebooted_due_to, reason.extra.value);
  }

#ifdef CONFIG_COREDUMP
  struct pbl_coredump_stored stored;
  if (pbl_coredump_stored_find(true /* unread_only */, &stored) == 0) {
    PBL_LOG_INFO("Unread coredump file is present!");
  }
#endif

  PBL_LOG_INFO("Reset causes: 0x%x", (unsigned int)reset_causes);

  // Core dumps always get an alert display, since the user asked for it.
  if (reason.code == RebootReasonCode_ForcedCoreDump) {
    crashed_ui_show_forced_core_dump();
  }

  reboot_reason_clear();
}
