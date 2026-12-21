# Accelerometer

An accelerometer reports batches of samples, shakes and double taps to the
listener a consumer registers, the accelerometer service in the Pebble
firmware. Drivers fill buffers the sensor class owns and hide the hardware
state, such as FIFO modes: the consumer asks for a sampling frequency and
a report latency, and the driver picks the configuration.

| | |
| --- | --- |
| Directory | `drivers/sensor` |
| Headers | `pbl/drivers/sensor.h`, `pbl/drivers/sensor/driver.h` |
| Kconfig | `CONFIG_SENSOR_ACCEL`, enabled by the application, selects `CONFIG_SENSOR` |
| Role | `ACCEL` |
| Samples | {doc}`../samples/drivers/sensor` |
| API | {apidoc}`API reference <drivers_sensor>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ST LIS2DU12 | `st,lis2du12` | `CONFIG_SENSOR_ACCEL_LIS2DUX12` |
| ST LIS2DUX12, with a {ref}`step counter <sensor-steps>` | `st,lis2dux12` | `CONFIG_SENSOR_ACCEL_LIS2DUX12` |
| ST LIS2DW12 | `st,lis2dw12` | `CONFIG_SENSOR_ACCEL_LIS2DW12` |
| ST LSM6DSO | `st,lsm6dso` | `CONFIG_SENSOR_IMU_LSM6DSO` |
| Simulator | — | `CONFIG_SENSOR_ACCEL_SIM` |
