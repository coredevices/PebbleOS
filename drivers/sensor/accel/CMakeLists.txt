# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources_ifdef(CONFIG_SENSOR_ACCEL_LIS2DUX12 lis2dux12.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_ACCEL_LIS2DW12 lis2dw12.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_ACCEL_SIM sim.c)
