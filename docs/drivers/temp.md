# Temperature sensor

A temperature sensor reads a temperature, such as that of the die.

| | |
| --- | --- |
| Directory | `drivers/sensor` |
| Headers | `pbl/drivers/sensor.h`, `pbl/drivers/sensor/driver.h` |
| Kconfig | `CONFIG_SENSOR_TEMP`, enabled by the application, selects `CONFIG_SENSOR` |
| Role | `DIE_TEMP` |
| Samples | {doc}`../samples/drivers/sensor` |
| API | {apidoc}`API reference <drivers_sensor>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF5 | `nordic,nrf52832-temp` | `CONFIG_SENSOR_TEMP_NRF5` |
| SiFli SF32LB | `sifli,sf32lb52-tsen` | `CONFIG_SENSOR_TEMP_SF32LB` |
| STM32F4 ADC | `st,stm32f4-adc-core` | `CONFIG_SENSOR_TEMP_STM32F4_ADC` |
| STM32H7 ADC | `st,stm32h7-adc` | `CONFIG_SENSOR_TEMP_STM32H7_ADC` |
| Simulator | — | `CONFIG_SENSOR_TEMP_SIM` |
