# SPDX-FileCopyrightText: 2026 Yusuf Sevim
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_pinctrl_stm32
  SOURCES
    drivers/base/device.c
    drivers/pinctrl/pinctrl.c
  OVERRIDES
    stm32f4_mmio
  INCLUDES
    tests/drivers/pinctrl_stm32/include
    soc/st/stm32f4
    soc/st/include
  DEFINES
    PBL_NO_LINKER_SCRIPT
    CONFIG_DEVICE_LOG_LEVEL=0
)
