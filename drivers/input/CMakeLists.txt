# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(input.c)
pbl_library_sources_ifdef(CONFIG_INPUT_ADBS_A320 adbs_a320.c)
pbl_library_sources_ifdef(CONFIG_INPUT_ADC_KEYS adc_keys.c)
pbl_library_sources_ifdef(CONFIG_INPUT_GPIO_KEYS gpio_keys.c)
pbl_library_sources_ifdef(CONFIG_INPUT_ROTARY_ENCODER rotary_encoder.c)
pbl_library_sources_ifdef(CONFIG_INPUT_TCA8418 tca8418.c)
pbl_library_sources_ifdef(CONFIG_INPUT_SDL sdl/sdl.c)
pbl_host_sources_ifdef(CONFIG_INPUT_SDL sdl/bottom.c)
pbl_add_subdirectory_ifdef(CONFIG_TOUCH touch)
