# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_accel_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/accel/sim.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pbl_unit_test(test_lis2dux12
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/accel/lis2dux12.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_ACCEL_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
    CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG=2000
    CONFIG_SENSOR_ACCEL_LIS2DUX12_WK_DUR_DEFAULT=0
    CONFIG_SENSOR_ACCEL_LIS2DUX12_WK_THS_DEFAULT=8
)

pbl_unit_test(test_mag_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/magnetometer/sim.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pbl_unit_test(test_ppg_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/ppg/sim.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pbl_unit_test(test_sensor
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)
