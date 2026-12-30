# PPG front end

A PPG front end lights LEDs and measures the light coming back on its
photodiodes: green, red and infrared intensity channels, the ambient light,
and the light it measures for wear detection. Its consumer sets the LED
current and the gain of each channel and receives batches of raw samples;
gain control and the algorithms that turn them into heart rate, SpO2 or
wear verdicts are the consumer's.

| | |
| --- | --- |
| Directory | `drivers/sensor/ppg` |
| Headers | `pbl/drivers/sensor.h`, `pbl/drivers/sensor/driver.h` |
| Kconfig | `CONFIG_SENSOR_PPG`, enabled by the application, selects `CONFIG_SENSOR` |
| Role | `PPG` |
| API | {apidoc}`API reference <drivers_sensor>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Goodix GH3x2x | `goodix,gh3026` | `CONFIG_SENSOR_PPG_GH3X2X` |
| Simulator | — | `CONFIG_SENSOR_PPG_SIM` |
