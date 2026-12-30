/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/reboot.h>
#include <pbl/logging/logging.h>

#include <pebble/services/runlevel.h>
#include <pebble/services/services.h>
#include <pebble/services/services_common.h>
#include <pebble/services/services_normal.h>

int services_early_init(void) {
#ifdef CONFIG_SERVICE_SERVICES_NORMAL
  return services_normal_early_init();
#else
  return 0;
#endif
}

void services_init(void) {
  services_common_init();

#ifdef CONFIG_SERVICE_SERVICES_NORMAL
  services_normal_init();
#endif
}

void services_set_runlevel(RunLevel runlevel) {
  PBL_ASSERT(runlevel < RunLevel_COUNT, "Unknown runlevel %d", runlevel);
  PBL_LOG_INFO("Setting runlevel to %d", runlevel);
  services_common_set_runlevel(runlevel);
#ifdef CONFIG_SERVICE_SERVICES_NORMAL
  services_normal_set_runlevel(runlevel);
#endif
}

static void prv_sys_off_prepare(enum pbl_sys_off_mode mode, void *user_data) {
  // Tear down Bluetooth, to avoid confusing the phone
  services_set_runlevel(RunLevel_BareMinimum);
}

PBL_SYS_OFF_HANDLER_DEFINE(services_restart, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_HIGH,
                           prv_sys_off_prepare, nullptr);
PBL_SYS_OFF_HANDLER_DEFINE(services_power_off, PBL_SYS_OFF_POWER_OFF_PREPARE, PBL_SYS_OFF_PRIO_HIGH,
                           prv_sys_off_prepare, nullptr);
