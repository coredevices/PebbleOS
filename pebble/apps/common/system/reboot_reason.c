/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/nvmem.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/sched.h>
#include <pbl/kernel/types.h>
#include <pbl/logging/logging.h>

#include <pebble/system/reboot_reason.h>

static_assert(sizeof(RebootReason) == sizeof(uint32_t[4]), "RebootReason is a funny size");

static void prv_read(RebootReason *reason) {
  if (pbl_nvmem_device_read(RETAINED, CONFIG_REBOOT_REASON_RETAINED_OFFSET, sizeof(*reason),
                            reason) != 0) {
    *reason = (RebootReason){};
  }
}

void reboot_reason_set(RebootReason *reason) {
  uint32_t current;

  if (pbl_nvmem_device_read(RETAINED, CONFIG_REBOOT_REASON_RETAINED_OFFSET, sizeof(current),
                            &current) == 0 &&
      current != 0U) {
    // It's not safe to log if we're called from an ISR or from a FreeRTOS critical section (basepri
    // != 0)
    if (!pbl_in_isr() && !pbl_irq_is_locked() && pbl_kernel_is_running()) {
      PBL_LOG_WRN("Reboot reason is already set");
    }
    return;
  }

  // One write: the hardware watchdog's expiry leaves little time to record a reason
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_REBOOT_REASON_RETAINED_OFFSET, sizeof(*reason),
                               reason);
}

static void prv_sys_off_prepare(enum pbl_sys_off_mode mode, void *user_data) {
  RebootReason reason;

  prv_read(&reason);
  reason.restarted_safely = true;
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_REBOOT_REASON_RETAINED_OFFSET, sizeof(uint32_t),
                               &reason);
}

PBL_SYS_OFF_HANDLER_DEFINE(reboot_reason_restart, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_LOW,
                           prv_sys_off_prepare, nullptr);
PBL_SYS_OFF_HANDLER_DEFINE(reboot_reason_power_off, PBL_SYS_OFF_POWER_OFF_PREPARE,
                           PBL_SYS_OFF_PRIO_LOW, prv_sys_off_prepare, nullptr);

void reboot_reason_get(RebootReason *reason) {
  prv_read(reason);
}

void reboot_reason_clear(void) {
  const RebootReason reason = {};

  (void)pbl_nvmem_device_write(RETAINED, CONFIG_REBOOT_REASON_RETAINED_OFFSET, sizeof(reason),
                               &reason);
}

uint32_t reboot_get_slot_of_last_launched_app(void) {
  uint32_t slot;

  if (pbl_nvmem_device_read(RETAINED, CONFIG_LAST_APP_SLOT_RETAINED_OFFSET, sizeof(slot), &slot) !=
      0) {
    return 0U;
  }

  return slot;
}

void reboot_set_slot_of_last_launched_app(uint32_t app_slot) {
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_LAST_APP_SLOT_RETAINED_OFFSET, sizeof(app_slot),
                               &app_slot);
}
