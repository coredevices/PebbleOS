# Magnetometer

A magnetometer reports batches of samples to the listener a consumer
registers, the compass service in the Pebble firmware, or runs a single
measurement for consumers that read it.

| | |
| --- | --- |
| Directory | `drivers/sensor` |
| Headers | `pbl/drivers/sensor.h`, `pbl/drivers/sensor/driver.h` |
| Kconfig | `CONFIG_SENSOR_MAG`, enabled by the application, selects `CONFIG_SENSOR` |
| Role | `MAG` |
| Samples | {doc}`../samples/drivers/sensor` |
| API | {apidoc}`API reference <drivers_sensor>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| MEMSIC MMC5603NJ | `memsic,mmc5603` | `CONFIG_SENSOR_MAG_MMC5603NJ` |
| Simulator | — | `CONFIG_SENSOR_MAG_SIM` |
