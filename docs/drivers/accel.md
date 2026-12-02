# Accelerometer

An accelerometer reports batches of samples, shakes and double taps to the
listener a consumer registers, the accelerometer service in the Pebble
firmware. Drivers keep no buffers and hide the hardware state, such as FIFO
modes: the consumer asks for a sampling interval and a batch size, and the
driver picks the configuration.

Consumers include `include/pbl/drivers/accel.h`, where the accelerometer
is opaque. Accelerometer drivers include
`include/pbl/drivers/accel/driver.h`, which adds the accelerometer
structure, its operations, the class state and initializer macros and the
calls only drivers make, as `pbl_accel_report_samples()`.

| | |
| --- | --- |
| Directory | `drivers/imu` |
| Headers | `pbl/drivers/accel.h`, `pbl/drivers/accel/driver.h` |
| Kconfig | `CONFIG_ACCEL`, enabled by the application |
| Role | `ACCEL` |
| Sample | {doc}`../samples/drivers/accel` |
| API | {apidoc}`API reference <drivers_accel>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ST LIS2DW12 | `st,lis2dw12` | `CONFIG_ACCEL_LIS2DW12` |
| ST LSM6DSO | `st,lsm6dso` | `CONFIG_ACCEL_LSM6DSO` |
| Simulator | — | `CONFIG_ACCEL_SIM` |
