# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(haptics.c)
pbl_library_sources_ifdef(CONFIG_HAPTICS_AW86225 aw86225.c)
pbl_library_sources_ifdef(CONFIG_HAPTICS_AW8623X aw8623x.c)
pbl_library_sources_ifdef(CONFIG_HAPTICS_DRV2604 drv2604.c)
pbl_library_sources_ifdef(CONFIG_HAPTICS_PWM pwm.c)
pbl_library_sources_ifdef(CONFIG_HAPTICS_SIM sim.c)
pbl_library_sources_ifdef(CONFIG_HAPTICS_SHELL shell.c)
