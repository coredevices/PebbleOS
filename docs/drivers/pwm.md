# PWM

A PWM controller drives numbered channels. A consumer takes its channel from
a devicetree `pwms` entry, and sets the output by applying a whole state at
once.

A controller may also output a sequence of periods with a duty cycle each,
which the drivers needing it ask for with `CONFIG_PWM_SEQUENCE`.

Consumers include `include/pbl/drivers/pwm.h`, where the
controller is opaque. Controller drivers include
`include/pbl/drivers/pwm/driver.h`, which adds the controller structure and
its operations.

| | |
| --- | --- |
| Directory | `drivers/pwm` |
| Header | `pbl/drivers/pwm.h`, `pbl/drivers/pwm/driver.h` |
| Kconfig | `CONFIG_PWM`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_pwm>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF5 | `nordic,nrf52832-pwm` | `CONFIG_PWM_NRF5` |
| Nordic nRF5 RTC PWM | `nordic,nrf52832-rtc-pwm` | `CONFIG_PWM_NRF5_RTC` |
| SiFli SF32LB GPTIM | `sifli,sf32lb52-gptim-pwm` | `CONFIG_PWM_SF32LB_GPTIM` |
| SiFli SF32LB LPTIM | `sifli,sf32lb52-lptim-pwm` | `CONFIG_PWM_SF32LB_LPTIM` |
