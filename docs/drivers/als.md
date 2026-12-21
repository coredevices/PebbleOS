# Ambient light sensor

An ambient light sensor reads raw counts, which a calibrated instance
converts to lux. Consumers prime it before they read, and code that would
disturb a reading, such as the backlight, suspends it.

Users include `include/pbl/drivers/als.h`, where the sensor is opaque.
Sensor drivers include `include/pbl/drivers/als/driver.h`, which adds the
sensor structure, its operations and the class state and initializer
macros.

| | |
| --- | --- |
| Directory | `drivers/als` |
| Headers | `pbl/drivers/als.h`, `pbl/drivers/als/driver.h` |
| Kconfig | `CONFIG_ALS`, enabled by the application |
| Role | `ALS` |
| Sample | {doc}`../samples/drivers/als` |
| API | {apidoc}`API reference <drivers_als>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Lite-On LTR-303ALS | `liteon,ltr303` | `CONFIG_ALS_LTR303` |
| TI OPT3001 | `ti,opt3001` | `CONFIG_ALS_OPT3001` |
| Sensortek W1160 | `sensortek,w1160` | `CONFIG_ALS_W1160` |
| Simulator | — | `CONFIG_ALS_SIM` |
