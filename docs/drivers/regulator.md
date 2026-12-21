# Regulator

A regulator is a power rail that consumers enable and disable with a use
count. Enabling waits the rail's enable time, so it is up when the call
returns. An optional supply may be absent: it counts as always on, so
enabling and disabling it do nothing.

A regulator may be supplied by another one, its `vin-supply` in the
devicetree, which it keeps on while it is on itself.

Consumers include `include/pbl/drivers/regulator.h`, where the
rail is opaque. Regulator drivers include
`include/pbl/drivers/regulator/driver.h`, which adds the rail structure,
its operations and the class state and initializer macros.

| | |
| --- | --- |
| Directory | `drivers/regulator` |
| Header | `pbl/drivers/regulator.h` |
| Kconfig | `CONFIG_REGULATOR`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_regulator>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB52 PMUC regulators | `sifli,sf32lb52-pmuc` | `CONFIG_REGULATOR_SF32LB52_PMUC` |
| SiFli SF32LB57 PMUC regulators | `sifli,sf32lb57-pmuc` | `CONFIG_REGULATOR_SF32LB57_PMUC` |
| Nordic nPM1300 regulators | `nordic,npm1300` | `CONFIG_REGULATOR_NPM1300` |
| Nordic nRF54L VREGMAIN | `nordic,nrf54l15-oscillators` | `CONFIG_REGULATOR_NRF54L` |
| ST STM32L5 PWR supplies | `st,stm32l5-pwr` | `CONFIG_REGULATOR_STM32L5_PWR` |
| Fixed regulators | `regulator-fixed` | `CONFIG_REGULATOR_FIXED` |
