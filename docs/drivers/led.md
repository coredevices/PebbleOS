# LED

An LED is set to a brightness and, on multicolor parts, a color. Consumers,
such as a backlight on an LED, keep the state and set it whole.

Consumers include `include/pbl/drivers/led.h`, where the LED is opaque.
LED drivers include `include/pbl/drivers/led/driver.h`, which adds the LED
structure, its operations and the class initializer macro.

| | |
| --- | --- |
| Directory | `drivers/led` |
| Headers | `pbl/drivers/led.h`, `pbl/drivers/led/driver.h` |
| Kconfig | `CONFIG_LED`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_led>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Awinic AW2016 | `awinic,aw2016` | `CONFIG_LED_AW2016` |
| GPIO LEDs | `gpio-leds` | `CONFIG_LED_GPIO` |
| Worldsemi WS2812B on SPI | `worldsemi,ws2812b` | `CONFIG_LED_WS2812B` |
| Worldsemi WS2812B on PWM | `worldsemi,ws2812b-pwm` | `CONFIG_LED_WS2812B_PWM` |
