# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(display.c round_mask.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_QEMU qemu.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_ILI9320 ili9320.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SDL sdl/sdl.c)
pbl_host_sources_ifdef(CONFIG_DISPLAY_SDL sdl/bottom.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SF32LB_LCDC sf32lb/lcdc.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SF32LB57_LCDC sf32lb/sf32lb57_lcdc.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SF32LB57_LCDC_JDI sf32lb/sf32lb57_lcdc_jdi.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SF32LB57_LCDC_QSPI sf32lb/sf32lb57_lcdc_qspi.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_STM32_LTDC stm32/ltdc.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SHARP_MEMORY sharp_memory/sharp_memory.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SNOWY pebble/snowy.c)
pbl_library_sources_ifdef(CONFIG_DISPLAY_SHELL shell.c)
