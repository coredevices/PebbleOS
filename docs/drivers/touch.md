# Touchscreen

A touchscreen reports touches and the gestures its controller recognizes to
the {doc}`input subsystem <../subsystems/input>`, mapped to display
coordinates from the devicetree. It is powered while it has users.

Users include `include/pbl/drivers/input/touch.h`, where the touchscreen is
opaque. Touchscreen drivers include `include/pbl/drivers/input/touch/driver.h`,
which adds the touchscreen structure, its operations, the class state and
initializer macros, the device lock and the calls only drivers make, as
`pbl_touch_report()`.

| | |
| --- | --- |
| Directory | `drivers/input/touch` |
| Headers | `pbl/drivers/input/touch.h`, `pbl/drivers/input/touch/driver.h` |
| Kconfig | `CONFIG_TOUCH`, enabled by the application |
| Role | `TOUCH` |
| Sample | {doc}`../samples/drivers/touch` |
| API | {apidoc}`API reference <drivers_touch>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Hynitron CST816 | `hynitron,cst816s` | `CONFIG_TOUCH_CST816` |
| TI ADS7846 | `ti,ads7846`, `ti,tsc2046` | `CONFIG_TOUCH_ADS7846` |
| FocalTech FT6x36 | `focaltech,ft6236` | `CONFIG_TOUCH_FT6236` |
| QEMU Touchscreen | `qemu,pebble-touch` | `CONFIG_TOUCH_QEMU` |
| SDL mouse | — | `CONFIG_TOUCH_SDL` |
