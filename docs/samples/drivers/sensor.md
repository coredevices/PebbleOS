# Sensors

This sample walks every device of the {doc}`sensor class
<../../drivers/sensor/index>` with `pbl_sensor_next()`, and reads
each type it measures once with `pbl_sensor_read()`. `PBL_SENSOR_SPEC()` of
just the type asks for the whole channel: the X, Y and Z of a vector, in the
device frame, or the value of a scalar. Values come in SI units times a
multiplier the sample picks so that each prints with 3 decimals: mm/s² for
m/s², nT for µT, Pa for kPa.

It enables `CONFIG_SENSOR` and no role, so it gets the driver of every
sensor the board's devicetree enables, whether the firmware uses it or not,
and runs on boards with any mix of them. On the emulator it reads the
simulated accelerometer, die temperature sensor, ambient light sensor and
magnetometer, the last enabled in its `boards/qemu_pebble_m33.conf`: the
emulator boards leave it off, having no magnetometer.
On asterix and obelix, `boards/asterix.conf` and `boards/obelix.conf`
enable the gyroscope role, `CONFIG_SENSOR_GYRO`, so the LSM6DSO measures
angular velocity too.

It then turns the console prompt on, with the `sensor` command of the
{doc}`shell <../../subsystems/shell>`, `CONFIG_SENSOR_SHELL`, to drive the
rest of the class by hand: attributes and the values they take, events, a
flush, and the batches and events of a sensor printed as they come.

```text
> sensor list
0: lsm6dso +shake
  accelerometer x 0
  accelerometer y 0
  accelerometer z 0
> sensor avail 0 accelerometer sampling-frequency
12500 26000 52000 104000 208000
> sensor stream 0 on
> sensor attr 0 accelerometer sampling-frequency 26000
26000
> sensor attr 0 accelerometer report-latency 500000
499993
accelerometer: 13 frames 38461 us apart, at 5046966 us: x=1.710 y=3.998 z=-8.867 m/s2
accelerometer: 13 frames 38483 us apart, at 5548095 us: x=1.721 y=4.105 z=-8.816 m/s2
> sensor event 0 shake on
shake: +z at 6714569 us
> sensor attr 0 accelerometer sampling-frequency 0
0
> sensor stream 0 off
```

```{pebbleos-sample}
:path: samples/drivers/sensor
:sources: src/main.c
:output:
```
