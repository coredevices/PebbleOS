# Reset

A reset controller drives reset lines. A consumer takes its line from the
devicetree and asserts or pulses it. An optional line may be absent, in which
case the calls on it do nothing.

Consumers include `include/pbl/drivers/reset.h`, where the
controller is opaque. Controller drivers include
`include/pbl/drivers/reset/driver.h`, which adds the controller structure,
its operations and the class state and initializer macros.

| | |
| --- | --- |
| Directory | `drivers/reset` |
| Header | `pbl/drivers/reset.h` |
| Kconfig | `CONFIG_RESET`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_reset>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB RCC | `sifli,sf32lb57-hpsys-rcc`, `sifli,sf32lb52-hpsys-rcc` | `CONFIG_RESET_SF32LB` |
| STM32 RCC | `st,stm32g4-rcc`, `st,stm32h743-rcc`, `st,stm32l5-rcc` | `CONFIG_RESET_STM32` |
