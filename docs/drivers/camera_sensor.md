# Image sensor

An image sensor sends frames over a video bus to the interface capturing
them, a {doc}`camera <camera>`, which reaches it through the port between
their devicetree nodes. The camera lists the modes of the sensor as its own,
and has it send frames in one of them while it captures. A stopped sensor
draws as little as it can.

Cameras include `include/pbl/drivers/camera/sensor.h`, where the sensor is
opaque. Sensor drivers include `include/pbl/drivers/camera/sensor/driver.h`,
which adds the sensor structure, its operations and the initializer macro.

| | |
| --- | --- |
| Directory | `drivers/camera/sensor` |
| Headers | `pbl/drivers/camera/sensor.h`, `pbl/drivers/camera/sensor/driver.h` |
| Kconfig | `CONFIG_CAMERA_SENSOR`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_camera_sensor>` |
