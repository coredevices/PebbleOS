# SPDX-FileCopyrightText: 2026 Yusuf Sevim
# SPDX-License-Identifier: Apache-2.0

pbl_clar_test(test_timer_stm32_rtc_alarm
  OVERRIDES
    stm32f4_mmio
  INCLUDES
    tests/drivers/timer_stm32_rtc/include
    soc/st/stm32f4
    soc/st/include
  DEFINES
    PBL_NO_LINKER_SCRIPT
    CONFIG_TIMER_STM32_RTC=1
    CONFIG_TIMER_STM32_RTC_ALARM=1
    PBL_SOC_IRQN_RTC_WKUP=3
    PBL_SOC_IRQN_RTC_Alarm=41
)
