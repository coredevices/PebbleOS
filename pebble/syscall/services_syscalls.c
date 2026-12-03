/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/syscall.h>

#include <pebble/services/alarms/alarm.h>
#include <pebble/services/notifications/notification_storage.h>

#ifdef CONFIG_SENSOR_PRESSURE
#include <pbl/drivers/sensor.h>
#endif

PBL_SYSCALL(bool, sys_alarm_get_next_enabled, (OUT, time_t *, timestamp_out)) {
  return alarm_get_next_enabled_alarm(timestamp_out);
}

PBL_SYSCALL(bool, sys_hrm_manager_is_hrm_present) {
#ifdef CONFIG_SERVICE_HRM
  return true;
#else
  return false;
#endif
}

PBL_SYSCALL(uint16_t, sys_notification_service_get_count) {
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  return notification_storage_get_count();
#else
  return 0;
#endif
}

PBL_SYSCALL(int, sys_pressure_read, (OUT, uint32_t *, pa)) {
#ifdef CONFIG_SENSOR_PRESSURE
  int32_t val;
  int ret;

  ret = pbl_sensor_read(PRESSURE, PBL_SENSOR_SPEC(PBL_SENSOR_PRESSURE), 1, &val, nullptr);
  if (ret != 0) {
    return ret;
  }

  *pa = (uint32_t)val;

  return 0;
#else
  return -ENODEV;
#endif
}
