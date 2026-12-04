/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/mmio.h>

#include <devicetree/regs.h>
#include <hardware/stm32f4_rtc.h>

//! LSE rate, from the devicetree
#define LSE_HZ PBL_DT_PROP_CLK_LSE_CLOCK_FREQUENCY

//! ISR value clearing @p flags and INIT
#define ISR_CLEAR(flags) (~((flags) | STM32F4_RTC_ISR_INIT) & STM32F4_RTC_ISR_MASK)

static inline uint32_t prv_getreg(uint32_t offset) {
  return pbl_readl(PBL_DT_REG_RTC + offset);
}

static inline void prv_putreg(uint32_t offset, uint32_t value) {
  pbl_writel(value, PBL_DT_REG_RTC + offset);
}

static inline void prv_modreg(uint32_t offset, uint32_t clear, uint32_t set) {
  prv_putreg(offset, (prv_getreg(offset) & ~clear) | set);
}

static inline void prv_exti_putreg(uint32_t offset, uint32_t value) {
  pbl_writel(value, PBL_DT_REG_EXTI + offset);
}

static inline void prv_exti_modreg(uint32_t offset, uint32_t clear, uint32_t set) {
  pbl_writel((pbl_readl(PBL_DT_REG_EXTI + offset) & ~clear) | set, PBL_DT_REG_EXTI + offset);
}

static inline void prv_wp_unlock(void) {
  prv_putreg(STM32F4_RTC_WPR_OFFSET, STM32F4_RTC_WPR_KEY1);
  prv_putreg(STM32F4_RTC_WPR_OFFSET, STM32F4_RTC_WPR_KEY2);
}

static inline void prv_wp_lock(void) {
  prv_putreg(STM32F4_RTC_WPR_OFFSET, STM32F4_RTC_WPR_LOCK);
}

//! Wait for an RTC ISR flag
int stm32_rtc_wait(uint32_t isr_flag);

//! Init shared by the clock source and the clock events
int stm32_rtc_init(const struct pbl_device *dev);
