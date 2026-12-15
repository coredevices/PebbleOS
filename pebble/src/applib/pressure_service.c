/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/syscall.h>

#include <pebble/applib/pressure_service.h>
#include <pebble/syscall/syscall.h>

#ifdef CONFIG_SENSOR_PRESSURE
#include <pbl/drivers/sensor.h>
#endif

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

bool pressure_service_peek(uint32_t *pressure_pa) {
  if (pressure_pa == nullptr) {
    return false;
  }

  return sys_pressure_read(pressure_pa) == 0;
}
