# Ambient light sensor

An ambient light sensor measures illuminance, in lux. Its scale covers the
optical path in front of the part, so it comes from the board when the
board calibrates it, and from the datasheet otherwise. Some convert once
per read; others also convert continuously while they have a sampling
frequency, for reads that return at once.

| | |
| --- | --- |
| Directory | `drivers/sensor` |
| Headers | `pbl/drivers/sensor.h`, `pbl/drivers/sensor/driver.h` |
| Kconfig | `CONFIG_SENSOR_ALS`, enabled by the application, selects `CONFIG_SENSOR` |
| Role | `ALS` |
| Samples | {doc}`../samples/drivers/sensor` |
| API | {apidoc}`API reference <drivers_sensor>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| TI OPT3001 | `ti,opt3001` | `CONFIG_SENSOR_LIGHT_OPT3001` |
| Sensortek W1160 | `sensortek,w1160` | `CONFIG_SENSOR_LIGHT_W1160` |
| Simulator | — | `CONFIG_SENSOR_LIGHT_SIM` |
