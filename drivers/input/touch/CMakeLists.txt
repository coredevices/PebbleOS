# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(touch.c)
pbl_library_sources_ifdef(CONFIG_TOUCH_ADS7846 ads7846.c)
pbl_library_sources_ifdef(CONFIG_TOUCH_CST816 cst816/cst816.c)
pbl_library_sources_ifdef(CONFIG_TOUCH_FT6236 ft6236.c)
pbl_library_sources_ifdef(CONFIG_TOUCH_QEMU qemu.c)
pbl_library_sources_ifdef(CONFIG_TOUCH_SDL sdl/sdl.c)
pbl_host_sources_ifdef(CONFIG_TOUCH_SDL sdl/bottom.c)
pbl_library_sources_ifdef(CONFIG_TOUCH_SHELL shell.c)
