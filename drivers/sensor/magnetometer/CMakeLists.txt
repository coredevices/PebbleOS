# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources_ifdef(CONFIG_SENSOR_MAG_MAG3110 mag3110.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_MAG_MMC5603NJ mmc5603nj.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_MAG_SIM sim.c)
