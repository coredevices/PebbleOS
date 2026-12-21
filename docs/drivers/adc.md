# ADC

An analog-to-digital converter reads channels in microvolts. A consumer takes
its channel from the `io-channels` property of its devicetree node.

Consumers include `include/pbl/drivers/adc.h`, where the ADC is
opaque. ADC drivers include `include/pbl/drivers/adc/driver.h`, which adds
the ADC structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/adc` |
| Header | `pbl/drivers/adc.h`, `pbl/drivers/adc/driver.h` |
| Kconfig | `CONFIG_ADC`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_adc>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB GPADC | `sifli,sf32lb52-gpadc`, `sifli,sf32lb57-gpadc` | `CONFIG_ADC_SF32LB_GPADC` |
| ST STM32F4 ADC | `st,stm32f4-adc` | `CONFIG_ADC_STM32F4` |
| ST STM32H7 and STM32L5 ADC | `st,stm32h7-adc`, `st,stm32l5-adc` | `CONFIG_ADC_STM32H7` |
