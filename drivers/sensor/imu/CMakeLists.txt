# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources_ifdef(CONFIG_SENSOR_IMU_BMI160 bmi160.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_IMU_LSM6DS3TRC lsm6ds3trc.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_IMU_LSM6DSO lsm6dso.c)
