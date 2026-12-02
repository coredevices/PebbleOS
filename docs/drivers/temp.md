# Temperature sensor

A temperature sensor reads a temperature, such as that of the die.

Users include `include/pbl/drivers/temp.h`, where the sensor is opaque.
Sensor drivers include `include/pbl/drivers/temp/driver.h`, which adds the
sensor structure, its operations and the class state and initializer
macros.

| | |
| --- | --- |
| Directory | `drivers/temp` |
| Headers | `pbl/drivers/temp.h`, `pbl/drivers/temp/driver.h` |
| Kconfig | `CONFIG_TEMP`, enabled by the application |
| Role | `TEMP` |
| Sample | {doc}`../samples/drivers/temp` |
| API | {apidoc}`API reference <drivers_temp>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF5 | `nordic,nrf52832-temp` | `CONFIG_TEMP_NRF5` |
| SiFli SF32LB | `sifli,sf32lb52-tsen` | `CONFIG_TEMP_SF32LB` |
| Simulator | — | `CONFIG_TEMP_SIM` |
