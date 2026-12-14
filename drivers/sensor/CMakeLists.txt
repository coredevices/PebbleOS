# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(sensor.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_SHELL shell.c)
add_subdirectory(accel)
add_subdirectory(imu)
add_subdirectory(light)
add_subdirectory(magnetometer)
add_subdirectory(ppg)
add_subdirectory(pressure)
add_subdirectory(temperature)
