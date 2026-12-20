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

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| GalaxyCore GC032A | `galaxycore,gc032a` | `CONFIG_CAMERA_SENSOR_GC032A` |
| OmniVision OV2640 | `ovti,ov2640` | `CONFIG_CAMERA_SENSOR_OV2640` |

The OV2640 sends 320x240 and 160x120 frames in `RGB565` or `YUYV`, and
frames of those sizes, 640x480 and 800x600 in `JPEG`, scaled from its SVGA
readout with a 24 MHz input clock. It is only reachable while
that clock runs, which the driver enables to identify it and while it sends
frames.

The GC032A sends 320x240 frames, in `RGB565_BE` or `YUYV`, with a 24 MHz
input clock, and its first frame some 220 ms after it is started. Like the
OV2640, it is only reachable while that clock runs.
