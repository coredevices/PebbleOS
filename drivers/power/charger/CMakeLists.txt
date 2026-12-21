# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(charger.c)
pbl_library_sources_ifdef(CONFIG_CHARGER_AW32001 aw32001.c)
pbl_library_sources_ifdef(CONFIG_CHARGER_MAX14690 max14690.c)
pbl_library_sources_ifdef(CONFIG_CHARGER_NPM1300 npm1300.c)
pbl_library_sources_ifdef(CONFIG_CHARGER_SF32LB57 sf32lb57.c)
pbl_library_sources_ifdef(CONFIG_CHARGER_SHELL shell.c)
pbl_library_sources_ifdef(CONFIG_CHARGER_SIM sim.c)
