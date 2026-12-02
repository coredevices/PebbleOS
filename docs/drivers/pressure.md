# Pressure sensor

A pressure sensor runs one conversion per read, and sleeps in between.

Users include `include/pbl/drivers/pressure.h`, where the sensor is opaque.
Sensor drivers include `include/pbl/drivers/pressure/driver.h`, which adds
the sensor structure, its operations and the class state and initializer
macros.

| | |
| --- | --- |
| Directory | `drivers/pressure` |
| Headers | `pbl/drivers/pressure.h`, `pbl/drivers/pressure/driver.h` |
| Kconfig | `CONFIG_PRESSURE`, enabled by the application |
| Role | `PRESSURE` |
| Sample | {doc}`../samples/drivers/pressure` |
| API | {apidoc}`API reference <drivers_pressure>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Bosch BMP380 and BMP390 | `bosch,bmp380` | `CONFIG_PRESSURE_BMP390` |
