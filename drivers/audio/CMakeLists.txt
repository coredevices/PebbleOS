# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(audio.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_AMP_GPIO amp_gpio.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_SF32LB_AUDCODEC sf32lb_audcodec.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_SF32LB52_PDM sf32lb52_pdm.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_STM32_SAI stm32_sai.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_STM32F4_I2S stm32f4_i2s.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_QEMU qemu.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_SIM_MIC sim_mic.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_NRF5_PDM nrf5_pdm.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_NRF5_I2S nrf5_i2s.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_DA7212 da7212.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_WM8994 wm8994.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_DMIC dmic.c)
pbl_library_sources_ifdef(CONFIG_AUDIO_SHELL shell.c)
