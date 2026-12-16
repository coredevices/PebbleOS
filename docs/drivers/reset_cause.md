# Reset cause

A reset cause is the block that latches why the system last reset, such as the
power or clock controller of the SoC. The device reads the cause when it comes
up, so it stays available after the latch is cleared for the next reset.

Users include `include/pbl/drivers/reset_cause.h`, where the reset cause
is opaque. Reset cause drivers include
`include/pbl/drivers/reset_cause/driver.h`, which adds the reset cause
structure, its operations and the class state and initializer macros.

| | |
| --- | --- |
| Directory | `drivers/reset_cause` |
| Headers | `pbl/drivers/reset_cause.h`, `pbl/drivers/reset_cause/driver.h` |
| Kconfig | `CONFIG_RESET_CAUSE`, enabled by the application |
| Role | `RESET_CAUSE` |
| API | {apidoc}`API reference <drivers_reset_cause>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF52 POWER | `nordic,nrf52832-clock` | `CONFIG_RESET_CAUSE_NRF52_POWER` |
| SiFli SF32LB PMUC | `sifli,sf32lb52-pmuc`, `sifli,sf32lb57-pmuc` | `CONFIG_RESET_CAUSE_SF32LB_PMUC` |
| ST STM32F4 RCC | `st,stm32f42xx-rcc` | `CONFIG_RESET_CAUSE_STM32F4_RCC` |
| ST STM32H7 RCC | `st,stm32h743-rcc` | `CONFIG_RESET_CAUSE_STM32H7_RCC` |
| QEMU | `qemu,pebble-sysctrl` | `CONFIG_RESET_CAUSE_QEMU` |
