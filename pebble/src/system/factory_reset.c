/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/bluetooth/prf_store.h>
#include <pbl/board/partitions.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/task_wdt/task_wdt.h>

#include <pebble/boot/bootbit.h>
#include <pebble/core/event_loop.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/clock.h>
#include <pebble/services/event_service.h>
#include <pebble/services/runlevel.h>
#include <pebble/shell/normal/app_idle_timeout.h>
#include <pebble/system/factory_reset.h>
#include <pebble/system/firmware_storage.h>
#include <pebble/system/reboot_reason.h>

#ifdef CONFIG_FS
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#endif
#ifdef CONFIG_SERVICE_BLOB_DB
#include <pebble/services/blob_db/pin_db.h>
#include <pebble/services/blob_db/reminder_db.h>
#endif
#ifdef CONFIG_SERVICE_TIMELINE
#include <pebble/services/timeline/event.h>
#endif

static bool s_in_factory_reset = false;

static void prv_factory_reset_non_pfs_data() {
  PBL_LOG_SYNC_INFO("Factory resetting...");

  // This function can block the background work queue for a long time.
  // Prevent callbacks being added to the background work queue so it doesn't overflow.
  pbl_sys_work_block(true /* block callbacks */);
  launcher_block_popups(true);

  worker_manager_disable();
  event_service_clear_process_subscriptions(PebbleTask_App);

  if (pbl_bt_prf_store_wipe() != 0) {
    PBL_LOG_ERR("Could not wipe the PRF store");
  }

  services_set_runlevel(RunLevel_BareMinimum);
  app_idle_timeout_stop();

  while (worker_manager_get_current_worker_md()) {
    // busy loop until the worker is killed
    pbl_sleep_ms(3);
  }

  clock_timezone_clear();
}

void factory_reset_set_reason_and_reset(void) {
  RebootReason reason = {RebootReasonCode_FactoryResetReset, 0};
  reboot_reason_set(&reason);
  pbl_reboot();
}

static void prv_factory_reset_post(bool should_shutdown) {
  if (should_shutdown) {
    pbl_power_off();
  }
  factory_reset_set_reason_and_reset();
}

void factory_reset(bool should_shutdown) {
  s_in_factory_reset = true;

  prv_factory_reset_non_pfs_data();

#ifdef CONFIG_FS
  // Commit to booting PRF before the filesystem wipe: it can take minutes,
  // and a reset in that window (watchdog, crash, power loss) must land in
  // PRF instead of rebooting a half-wiped normal firmware.
  // "First use" is part of the PRF image for Snowy.
  (void)bootbit_set(BOOTBIT_FORCE_PRF);
#ifdef CONFIG_BOOT_PBLBOOT
  // Invalidate both firmware slots so the bootloader doesn't boot into them
  firmware_storage_invalidate_firmware_slot(0);
  firmware_storage_invalidate_firmware_slot(1);
#endif

  // Formatting PFS holds its mutex across the erase, blocking concurrent
  // writes from the App task that would otherwise survive into a freshly-erased region.
  pbl_fs_format("/");
#else
  int ret = pbl_flash_partition_erase(PART_FILESYSTEM, 0U, PART_FILESYSTEM_SIZE);
  if (ret != 0) {
    PBL_LOG_ERR("Filesystem erase failed (%d)", ret);
  }
#endif

  prv_factory_reset_post(should_shutdown);
}

#ifdef CONFIG_FS
void close_db_files() {
  // Deinit the databases and any clients
#ifdef CONFIG_SERVICE_TIMELINE
  timeline_event_deinit();
#endif
#ifdef CONFIG_SERVICE_BLOB_DB
  reminder_db_deinit();
  pin_db_deinit();
#endif
}

static void prv_remove_all_files(void) {
  struct pbl_fs_dir dir;
  if (pbl_fs_opendir(&dir, "/") < 0) {
    return;
  }

  struct pbl_fs_dirent *entry = pbl_malloc_check(sizeof(*entry));
  char *path = pbl_malloc_check(sizeof("/") + PBL_FS_NAME_MAX);
  while ((pbl_fs_readdir(&dir, entry) == 0) && (entry->name[0] != '\0')) {
    strcpy(path, "/");
    strcat(path, entry->name);
    pbl_fs_unlink(path);
  }

  pbl_free(path);
  pbl_free(entry);
  pbl_fs_closedir(&dir);
}

void factory_reset_fast(void *unused) {
  s_in_factory_reset = true;

  // Lots of flash work follows before the reset.
  pbl_task_wdt_suspend(0);

  close_db_files();

  prv_factory_reset_non_pfs_data();

  prv_remove_all_files();

  prv_factory_reset_post(false /* should_shutdown */);
}
#endif // CONFIG_FS

bool factory_reset_ongoing(void) {
  return s_in_factory_reset;
}
