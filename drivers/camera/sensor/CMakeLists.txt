# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(sensor.c)
pbl_library_sources_ifdef(CONFIG_CAMERA_SENSOR_GC032A gc032a.c)
pbl_library_sources_ifdef(CONFIG_CAMERA_SENSOR_OV2640 ov2640.c)
