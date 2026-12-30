# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(nonfree pebbleos-nonfree)

if(CONFIG_NRF_FUEL_GAUGE)
  if(CONFIG_CPU_HAS_FPU AND NOT CONFIG_FP_SOFTFP_ABI)
    set(fuel_gauge_float hard-float)
  else()
    set(fuel_gauge_float soft-float)
  endif()
  if(CONFIG_CPU_CORTEX_M4)
    set(fuel_gauge_lib ${nonfree}/npm1300/nrf_fuel_gauge/lib/cortex-m4/${fuel_gauge_float})
  elseif(CONFIG_ARMV8_M_MAINLINE)
    set(fuel_gauge_lib ${nonfree}/npm1300/nrf_fuel_gauge/lib/cortex-m33/${fuel_gauge_float})
  endif()
  pbl_include_directories(
    ${nonfree}/npm1300/nrf_fuel_gauge/include
    ${nonfree}/npm1300/models
  )
  pbl_library_import(nrf_fuel_gauge ${fuel_gauge_lib})
endif()

if(CONFIG_CST816_FW)
  if(CONFIG_BOARD_OBELIX)
    pbl_include_directories(${nonfree}/cst816/obelix)
  elseif(CONFIG_BOARD_GETAFIX)
    pbl_include_directories(${nonfree}/cst816/getafix)
  else()
    message(FATAL_ERROR "no CST816 firmware for board ${PBL_BOARD}")
  endif()
endif()

if(CONFIG_REMOTEPROC_SF32LB)
  if(CONFIG_SOC_SF32LB57)
    pbl_include_directories(${nonfree}/sf32lb57)
  else()
    pbl_include_directories(${nonfree}/sf32lb52)
  endif()
endif()

if(CONFIG_DISPLAY_SNOWY)
  pbl_compile_options(--embed-dir=${CMAKE_CURRENT_SOURCE_DIR}/${nonfree}/pebble)
endif()

if(CONFIG_WIFI_AIC8800)
  pbl_compile_options(--embed-dir=${CMAKE_CURRENT_SOURCE_DIR}/${nonfree})
endif()

if(CONFIG_BT_HCI_TI_CC256X)
  pbl_compile_options(--embed-dir=${CMAKE_CURRENT_SOURCE_DIR}/${nonfree}/ti)
endif()

if(CONFIG_HRM_BACKEND_GOODIX)
  set(gh3x2x ${nonfree}/gh3x2x)
  pbl_library_import(star-mc1_arm-gcc14.2.1_softfp+Os_common_dl ${gh3x2x}/algo_lib/COMMON_DL)
  pbl_library_import(star-mc1_arm-gcc14.2.1_softfp+Os_common_dsp ${gh3x2x}/algo_lib/COMMON_DSP)
  pbl_library_import("GitInfo_star-mc1-arm-none-eabi-gcc1421(softfp+Os)" ${gh3x2x}/algo_lib/HR)
  pbl_library_import(star-mc1_arm-gcc14.2.1_softfp+Os_hrv ${gh3x2x}/algo_lib/HRV)
  pbl_library_import(star-mc1_arm-gcc14.2.1_softfp+Os_nadt ${gh3x2x}/algo_lib/NADT)
  pbl_library_import(star-mc1_arm-gcc14.2.1_softfp+Os_spo2 ${gh3x2x}/algo_lib/SPO2)

  file(GLOB sources CONFIGURE_DEPENDS
    ${gh3x2x}/algo_lib/algo_params/HR/04_EXCLUSIVE/*.c
    ${gh3x2x}/algo_lib/algo_params/SPO2/*.c
  )
  pbl_library_named(hrm_goodix)
  pbl_library_sources(
    ${sources}
    ${gh3x2x}/algo_lib/algo_params/goodix_hrv_config.c
    ${gh3x2x}/algo_lib/algo_params/goodix_nadt_config.c
    hrm_goodix.c
  )
  pbl_library_include_directories(
    ${gh3x2x}/algo_lib/inc
    ${gh3x2x}/algo_lib/algo_params/HR/04_EXCLUSIVE
  )
  pbl_library_compile_options(-Wno-sign-compare -Wno-type-limits)
endif()

if(CONFIG_MPSL)
  if(CONFIG_FP_SOFTFP_ABI)
    set(nordic_float softfp-float)
  else()
    set(nordic_float hard-float)
  endif()
  if(CONFIG_SOC_NRF54LM20A)
    set(nordic_soc nrf54lm)
  else()
    set(nordic_soc nrf54l)
  endif()
  pbl_include_directories(${nonfree}/nordic/mpsl/include)
  pbl_library_import(mpsl ${nonfree}/nordic/mpsl/lib/${nordic_soc}/${nordic_float})
  pbl_library_import(mpsl_fem_common ${nonfree}/nordic/mpsl/fem/common/lib/${nordic_soc}/${nordic_float})
  add_subdirectory(mpsl)
endif()

if(CONFIG_BT_HCI_NRF_SDC)
  if(CONFIG_BT_HCI_NRF_SDC_MULTIROLE)
    set(sdc_variant multirole)
  else()
    set(sdc_variant peripheral)
  endif()
  pbl_include_directories(${nonfree}/nordic/softdevice_controller/include)
  pbl_library_import(softdevice_controller_${sdc_variant}
    ${nonfree}/nordic/softdevice_controller/lib/${nordic_soc}/${nordic_float})
endif()
