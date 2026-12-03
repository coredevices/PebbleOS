# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_flash_api
  SOURCES
    drivers/base/device.c
    drivers/flash/flash.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_FLASH_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_spi_nor
  SOURCES
    drivers/base/device.c
    drivers/flash/flash.c
    drivers/flash/gd25lq255e.c
    drivers/flash/gd25q256e.c
    drivers/flash/py25q128ha.c
    drivers/flash/otp.c
    drivers/flash/spi_nor.c
    drivers/regulator/regulator.c
    drivers/spi/mem/spi_mem.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_FLASH_LOG_LEVEL=0
    CONFIG_DRIVER_SPI_MEM_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_i2c
  SOURCES
    drivers/base/device.c
    drivers/i2c/i2c.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_I2C_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_accel_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/accel/sim.c
    tests/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_mag_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/magnetometer/sim.c
    tests/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_ppg_sim
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
    drivers/sensor/ppg/sim.c
    tests/fakes/fake_rtc.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_sensor
  SOURCES
    drivers/base/device.c
    drivers/sensor/sensor.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_SENSOR_LOG_LEVEL=0
  OVERRIDES dummy_board
)

pbl_clar_test(test_flash_partition
  SOURCES
    tests/fakes/fake_spi_flash.c
    tests/pebble/drivers/flash_partitions_single_slot.c
)
