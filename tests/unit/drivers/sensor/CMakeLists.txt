# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_accel_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/accel/sim.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pbl_clar_test(test_mag_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/magnetometer/sim.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pbl_clar_test(test_ppg_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/ppg/sim.c
    tests/unit/support/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)

pbl_clar_test(test_sensor
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
)
