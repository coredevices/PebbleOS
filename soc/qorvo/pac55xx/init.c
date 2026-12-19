/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/print.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/pac55xx_gpio.h>
#include <hardware/pac55xx_memctl.h>
#include <hardware/pac55xx_scc.h>

#define MEMCTL(reg) (PBL_DT_REG_MEMCTL + PAC55XX_MEMCTL_##reg##_OFFSET)

// The flash reads at up to 25 MHz: 2 wait states, and 6 more for the fastest HCLK, 150 MHz
#define FLASH_WSTATE 6U

#ifdef CONFIG_SOC_PAC55XX_RECOVERY

#if defined(CONFIG_SOC_PAC55XX_RECOVERY_PORT_A)
#define RECOVERY_PORT 0U
#elif defined(CONFIG_SOC_PAC55XX_RECOVERY_PORT_B)
#define RECOVERY_PORT 1U
#elif defined(CONFIG_SOC_PAC55XX_RECOVERY_PORT_C)
#define RECOVERY_PORT 2U
#elif defined(CONFIG_SOC_PAC55XX_RECOVERY_PORT_D)
#define RECOVERY_PORT 3U
#elif defined(CONFIG_SOC_PAC55XX_RECOVERY_PORT_E)
#define RECOVERY_PORT 4U
#elif defined(CONFIG_SOC_PAC55XX_RECOVERY_PORT_F)
#define RECOVERY_PORT 5U
#else
#define RECOVERY_PORT 6U
#endif

#define RECOVERY_PIN PBL_BIT(CONFIG_SOC_PAC55XX_RECOVERY_PIN)
#if CONFIG_SOC_PAC55XX_RECOVERY_IDLE_PIN >= 0
#define RECOVERY_PULLUPS (RECOVERY_PIN | PBL_BIT(CONFIG_SOC_PAC55XX_RECOVERY_IDLE_PIN))
#else
#define RECOVERY_PULLUPS RECOVERY_PIN
#endif
#define RECOVERY_PUEN (PBL_DT_REG_SCC + PAC55XX_SCC_PXPUEN_OFFSET(RECOVERY_PORT))
#define RECOVERY_IN \
  (PBL_DT_REG_PINCTRL + RECOVERY_PORT * PAC55XX_GPIO_PORT_STRIDE + PAC55XX_GPIO_IN_OFFSET)

// Longer than a character of zeros down to 9600 bps, so that traffic on a receive pin does not
// hold the boot
#define RECOVERY_HOLD_US   2000U
#define RECOVERY_SAMPLE_US 10U
// For the pull-ups, and for an adapter to follow the idle pin
#define RECOVERY_SETTLE_US 1000U

static bool prv_recovery_pin_low(void) {
  return (pbl_readl(RECOVERY_IN) & RECOVERY_PIN) == 0U;
}

static void prv_recovery(void) {
  bool held = true;

  pbl_modifyl(0U, RECOVERY_PULLUPS, RECOVERY_PUEN);
  pbl_busy_wait_us(RECOVERY_SETTLE_US);

  for (uint32_t t = 0U; t < RECOVERY_HOLD_US && held; t += RECOVERY_SAMPLE_US) {
    held = prv_recovery_pin_low();
    pbl_busy_wait_us(RECOVERY_SAMPLE_US);
  }

  while (held && prv_recovery_pin_low()) {
  }

  pbl_modifyl(RECOVERY_PULLUPS, 0U, RECOVERY_PUEN);
}

#endif // CONFIG_SOC_PAC55XX_RECOVERY

#ifdef CONFIG_SOC_PAC55XX_RAM_ECC

extern const uint8_t __RAM_start__[];
extern const uint8_t __kernel_ram_end__[];

// Words written with the error correction off fail it once it is on: every word is written
// before anything reads the RAM
PBL_NAKED void pbl_soc_reset_hook(void) {
  __asm volatile(
      "  ldr r0, =%[memctl]      \n"
      "  ldr r1, =%[unlock]      \n"
      "  str r1, [r0, %[lock]]   \n"
      "  ldr r1, [r0, %[ctl]]    \n"
      "  bic r1, r1, %[eccdis]   \n"
      "  orr r1, r1, %[seie]     \n"
      "  str r1, [r0, %[ctl]]    \n"
      "  movs r1, #0             \n"
      "  str r1, [r0, %[lock]]   \n"
      "  ldr r0, =%[start]       \n"
      "  ldr r2, =%[end]         \n"
      "1:                        \n"
      "  str r1, [r0], #4        \n"
      "  cmp r0, r2              \n"
      "  blo 1b                  \n"
      "  bx lr                   \n"
      "  .ltorg                  \n"
      :
      : [memctl] "i"(PBL_DT_REG_MEMCTL), [unlock] "i"(MEMCTL_FLASHLOCK_MEMCTL),
        [lock] "i"(PAC55XX_MEMCTL_FLASHLOCK_OFFSET), [ctl] "i"(PAC55XX_MEMCTL_MEMCTL_OFFSET),
        [eccdis] "i"(MEMCTL_MEMCTL_ECCDIS), [seie] "i"(MEMCTL_MEMCTL_SEIE),
        [start] "i"(__RAM_start__), [end] "i"(__kernel_ram_end__)
      : "r0", "r1", "r2", "cc");
}

// The word stays wrong in the RAM until it is written again: one report
static void prv_ram_error(void) {
  pbl_writel(MEMCTL_MEMSTATUS_SE, MEMCTL(MEMSTATUS));
  pbl_irq_disable(PBL_IRQN(MEMCTL));
  pbl_print("RAM: bit error corrected\n");
}

PBL_IRQ_CONNECT(MEMCTL, PBL_IRQ_PRIO_LOWEST, prv_ram_error, , 0);

#endif // CONFIG_SOC_PAC55XX_RAM_ECC

void pbl_soc_early_init(void) {
  // Busy waits count CPU cycles, on the ring oscillator out of reset
  pbl_cycles_per_sec_set(PAC55XX_ROSC_HZ);

#ifdef CONFIG_SOC_PAC55XX_RECOVERY
  prv_recovery();
#endif

  // The wait states of the fastest HCLK, which the clock tree may run at, with the cache. MCLK
  // stays on the ring oscillator, within the range of flash reads whatever HCLK is.
  pbl_writel(MEMCTL_FLASHLOCK_MEMCTL, MEMCTL(FLASHLOCK));
  pbl_modifyl(MEMCTL_MEMCTL_WSTATE_MASK | MEMCTL_MEMCTL_CACHEDIS | MEMCTL_MEMCTL_MCLKSEL,
              PBL_FIELD_PREP(MEMCTL_MEMCTL_WSTATE_MASK, FLASH_WSTATE), MEMCTL(MEMCTL));
  pbl_writel(0U, MEMCTL(FLASHLOCK));

#ifdef CONFIG_SOC_PAC55XX_RAM_ECC
  pbl_irq_enable(PBL_IRQN(MEMCTL));
#endif
}
