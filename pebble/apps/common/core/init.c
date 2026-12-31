/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/init.h>
#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/drivers/haptics.h>
#include <pbl/drivers/reset_cause.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/mpu.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/backend.h>
#include <pbl/logging/backend_flash.h>
#include <pbl/logging/logging.h>
#include <pbl/task_wdt/task_wdt.h>

#include <nimble/nimble_port_pbl.h>
#include <pebble/boot/bootbit.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/init.h>
#include <pebble/core/input_buttons.h>
#include <pebble/core/main_queue.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/core/task_init.h>
#include <pebble/debug/debug.h>
#include <pebble/process_management/app_throttle.h>
#include <pebble/process_management/process_regions.h>
#include <pebble/resource/resource.h>
#include <pebble/resource/system_resource.h>
#ifdef CONFIG_MODDABLE_XIP
#include <pebble/applib/moddable/moddable_xip.h>
#endif
#include <pebble/services/boot_splash.h>
#include <pebble/services/clock.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/mfg_info.h>
#include <pebble/services/prf_update.h>
#include <pebble/services/services.h>
#include <pebble/system/firmware_storage.h>
#include <pebble/system/task_wdt.h>
#include <pebble/system/version.h>
#include <pebble/ui/system_ui.h>
#ifdef CONFIG_QEMU_SERIAL
#include <pebble/debug/qemu/serial.h>
#endif

#ifdef CONFIG_FIRMWARE_MFG
#define MODE ", manufacturing mode"
#elifdef CONFIG_FIRMWARE_METADATA_RECOVERY
#define MODE ", recovery mode"
#else
#define MODE ""
#endif

static void print_splash_screen(void) {
  const char *slot = "";

  if (TINTIN_METADATA.is_dual_slot && !TINTIN_METADATA.is_recovery_firmware) {
    slot = TINTIN_METADATA.is_slot_0 ? ", slot 0" : ", slot 1";
  }

  PBL_LOG_ALWAYS("PebbleOS %s" MODE "%s", TINTIN_METADATA.version_tag, slot);
}

static void init_drivers(void) {
  (void)pbl_flash_partition_protect(PART_SAFE_FIRMWARE);

#ifdef CONFIG_HAPTICS
  uint8_t haptics_cali[PBL_HAPTICS_CALIBRATION_SIZE_MAX];
  size_t haptics_cali_len = mfg_info_get_haptics_cali(haptics_cali);
  if (haptics_cali_len != 0U) {
    (void)pbl_haptics_set_calibration(HAPTICS, haptics_cali, haptics_cali_len);
  }
#endif
}

#ifdef CONFIG_BOOT_STABILITY_BITS
static void uptime_callback(struct pbl_work *work) {
  PBL_LOG_VERBOSE("Uptime reached 15 minutes, set stable bit.");
  (void)bootbit_set(BOOTBIT_FW_STABLE);
}

static PBL_DELAYED_WORK_DEFINE(s_uptime_timer, uptime_callback);
#endif

static void prv_resource_banks_region_add(void) {
#if defined(CONFIG_MMAP_RESOURCES) && defined(CONFIG_MPU)
#ifdef PART_SYSTEM_RESOURCES_BANK_1_OFFSET
  static_assert(PART_SYSTEM_RESOURCES_BANK_0_OFFSET + PART_SYSTEM_RESOURCES_BANK_0_SIZE ==
                    PART_SYSTEM_RESOURCES_BANK_1_OFFSET,
                "resource banks must be contiguous");
#endif

  // System resources are served as pointers into the memory mapped banks.
  static const struct pbl_mpu_region s_region = {
    .name = "resource banks",
    .base = CONFIG_FLASH_BASE + PART_SYSTEM_RESOURCES_BANK_0_OFFSET,
#ifdef PART_SYSTEM_RESOURCES_BANK_1_OFFSET
    .size = PART_SYSTEM_RESOURCES_BANK_0_SIZE + PART_SYSTEM_RESOURCES_BANK_1_SIZE,
#else
    .size = PART_SYSTEM_RESOURCES_BANK_0_SIZE,
#endif
    .attr = PBL_MPU_P_RO_U_RO | PBL_MPU_NORMAL_WT | PBL_MPU_SHAREABLE,
  };
  int ret = pbl_mpu_region_add(&s_region);
  if (ret < 0) {
    pbl_panic("resource banks MPU region failed %d", ret);
  }
#endif
}

static void prv_task_init(void *data) {
  task_init();
}

//! The kernel runs the system work queues; give them the system's watchdog and identities.
static void prv_sys_workq_init(void) {
  pebble_task_register(PebbleTask_SysWorkq, pbl_workq_get_thread(&pbl_sys_workq));
  pebble_task_register(PebbleTask_SysWorkqHigh, pbl_workq_get_thread(&pbl_sys_workq_high));
  int ret = app_throttle_init();
  if (ret < 0) {
    pbl_panic("sys workq watchdog failed %d", ret);
  }
  ret = pbl_task_wdt_add_workq(&pbl_sys_workq_high, CONFIG_TASK_WDT_TIMEOUT_MS, nullptr, nullptr);
  if (ret < 0) {
    pbl_panic("sys workq high watchdog failed %d", ret);
  }
  // rand() keeps its state per thread.
  pbl_sys_work_call(prv_task_init, nullptr);
  if (!pbl_sys_work_call_high(prv_task_init, nullptr)) {
    pbl_panic("sys workq high init failed");
  }
}

void pebble_init(void) {
  int ret;

  pebble_task_register(PebbleTask_Main, pbl_thread_current());
  process_regions_thread_init();

  print_splash_screen();

  clock_restore_time();

#ifdef CONFIG_FIRMWARE_METADATA_RECOVERY
  (void)bootbit_clear(BOOTBIT_RECOVERY_START_IN_PROGRESS);
#endif

  static pbl_reset_cause_t s_reset_causes;
#ifdef CONFIG_RESET_CAUSE
  if (pbl_reset_cause_get(RESET_CAUSE, &s_reset_causes) == 0) {
    (void)pbl_reset_cause_clear(RESET_CAUSE);
  }
#endif
#ifdef CONFIG_WATCHDOG_CALLBACK
  task_wdt_watch_hw_expiry();
#endif

  task_init();

  prv_resource_banks_region_add();

  system_applib_init();

  prv_sys_workq_init();

  main_queue_init();

  // After the timer service, which the display may use
  boot_splash_start();

  // Suspend the task watchdog while the rest of the system comes up.
  pbl_task_wdt_suspend(30 * 1000);

  init_drivers();

  clock_init();

#ifdef CONFIG_LOG_BACKEND_FLASH
  pbl_log_flash_init();
#endif

  debug_init(s_reset_causes);

  ret = services_early_init();
  if (ret != 0) {
    pbl_panic("early services init failed %d", ret);
  }

  debug_print_last_launched_app();

  // Do this early before things can screw ith it.
  check_prf_update();

#if defined(CONFIG_BOOT_PBLBOOT) && defined(CONFIG_FIRMWARE_AREA_RECOVERY)
  // Invalidate slot0/1 when booting PRF, so we force main firmware re-install
  firmware_storage_invalidate_firmware_slot(0);
  firmware_storage_invalidate_firmware_slot(1);
#endif

  // When there are new system resources waiting to be installed, this call
  // will actually install them:
  resource_init();

  ret = system_resource_init();
  if (ret != 0) {
    pbl_panic("system resources init failed %d", ret);
  }

#ifdef CONFIG_MODDABLE_XIP
  moddable_xip_boot_install();
#endif

  // Stop boot splash before initializing compositor
  boot_splash_stop();
  // Can't use the compositor framebuffer until the compositor is initialized
  compositor_init();
  system_ui_init();

#ifdef CONFIG_QEMU_SERIAL
  qemu_serial_init();
#endif
  pbl_bt_init();
  pebble_task_register(PebbleTask_BTHost, nimble_port_pbl_host_thread());
#if NIMBLE_CFG_CONTROLLER
  pebble_task_register(PebbleTask_BTController, nimble_port_pbl_ll_thread());
#endif
#if defined(CONFIG_NIMBLE_HCI_DRIVER)
  pebble_task_register(PebbleTask_BTHCI, nimble_port_pbl_hci_thread());
#endif

  services_init();

#ifdef CONFIG_ANALYTICS
  // After the services its storages use
  pbl_analytics_init();
#endif

  (void)bootbit_reset_loop_count_set(0U);

  ret = pbl_task_wdt_add(nullptr, CONFIG_TASK_WDT_TIMEOUT_MS, nullptr, nullptr);
  if (ret < 0) {
    pbl_panic("main watchdog failed %d", ret);
  }

#ifdef CONFIG_BOOT_STABILITY_BITS
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_uptime_timer, PBL_MSEC(15 * 60 * 1000));
#else
  (void)bootbit_set(BOOTBIT_FW_STABLE);
#endif

  input_buttons_enable();

  pbl_task_wdt_resume();
}
