# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
file(GLOB_RECURSE sources CONFIGURE_DEPENDS *.c)
pbl_filter_sources(sources EXCLUDE
  mfg_audio.c
  mfg_hrm_ctr_leakage_obelix.c
  mfg_mag.c
  mfg_mic.c
  mfg_mic_getafix.c
  mfg_speaker.c
  mfg_touch.c
)
pbl_library_sources(${sources})
pbl_library_sources_ifdef(CONFIG_AUDIO mfg_audio.c)
pbl_library_sources_ifdef(CONFIG_BOARD_GETAFIX mfg_mic_getafix.c)
pbl_library_sources_ifdef(CONFIG_MFG_HRM_CTR_LEAKAGE mfg_hrm_ctr_leakage_obelix.c)
pbl_library_sources_ifdef(CONFIG_SENSOR_MAG mfg_mag.c)
pbl_library_sources_ifdef(CONFIG_SPEAKER mfg_speaker.c)
pbl_library_sources_ifdef(CONFIG_TOUCH mfg_touch.c)
if(CONFIG_MIC AND CONFIG_SPEAKER)
  pbl_library_sources(mfg_mic.c)
endif()
