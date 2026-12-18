# GPIO

A GPIO port is an SoC port or a peripheral with GPIOs on it. A pin carries
its wiring flags (polarity, pulls, open drain), so callers deal in logical
levels. GPIO ports also provide interrupt lines, through the
{doc}`interrupt controller <intc>` class. An optional pin may be absent, in
which case configuring and driving it do nothing and it reads as inactive.

Pins read or driven together, as the lines of a sensor giving a code, are
gathered once in a `struct pbl_gpio_array`. Pins all on one port that reads
or drives several at once are then read or driven in one go, and those
following each other on it without rearranging their bits; others are handled
one by one. A port may do so for reads only, or for writes only. Ports handle
pins at once in banks of 32, so an array spanning two banks is also handled
one by one. Absent pins are left out, and do not keep the others from being
handled at once.

A pin interrupts only if its port has a line for it. Where the lines come
from a controller keeping state only for those the devicetree uses, an
interrupt on another pin, as from the `gpio irq` shell command, fails with
`-EINVAL`.

Consumers include `include/pbl/drivers/gpio.h`, where the port is
opaque. Port drivers include `include/pbl/drivers/gpio/driver.h`, which adds
the port structure, its operations and the hogs.

| | |
| --- | --- |
| Directory | `drivers/gpio` |
| Headers | `pbl/drivers/gpio.h`, `pbl/drivers/gpio/driver.h` |
| Kconfig | `CONFIG_GPIO`, selected by the drivers and code that use it; `CONFIG_GPIO_HOG` for the hogs |
| API | {apidoc}`API reference <drivers_gpio>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF5 | `nordic,nrf52832-gpio` | `CONFIG_GPIO_NRF5` |
| SiFli SF32LB | `sifli,sf32lb57-gpio`, `sifli,sf32lb52-gpio` | `CONFIG_GPIO_SF32LB` |
| ST STM32 | `st,stm32g431-pinctrl`, `st,stm32h743-pinctrl`, `st,stm32l562-pinctrl` | `CONFIG_GPIO_STM32` |
| Raspberry Pi RP2350 | `raspberrypi,rp2350a-pinctrl`, `raspberrypi,rp2350b-pinctrl` | `CONFIG_GPIO_RP2350` |
| GigaDevice GD32 | `gd,gd32e507-pinctrl` | `CONFIG_GPIO_GD32_AFIO` |
| QEMU GPIO | `qemu,pebble-gpio` | `CONFIG_GPIO_QEMU` |
| Nordic nPM1300 GPIO | `nordic,npm1300` | `CONFIG_GPIO_NPM1300` |

## Hogs

A line no driver takes can be held by its port, as with the GPIO hogs of
Linux: the reset of a part that is not used, a strap, a switch that has to
stay as it is. A hog is a child of the controller's node with `gpio-hog`,
the pin and its flags in `gpios`, without a phandle, and one of `input`,
`output-low` and `output-high`. The level is logical, so `output-high` on a
`GPIO_ACTIVE_LOW` pin drives it low. `line-name` names the line.

```dts
&gpio0 {
	sensor-reset-hog {
		gpio-hog;
		gpios = <3 GPIO_ACTIVE_LOW>;
		output-high;
		line-name = "sensor-reset";
	};
};
```

The port configures its hogs when it is initialized, after its driver's own
init, the way a consumer would configure them. A hog that fails fails the
port. Nothing keeps a consumer from a hogged pin: a hog is for a pin without
one.

Hogs need `CONFIG_GPIO_HOG`: without it those of the tree are ignored, and
the class has nothing for them. A board whose hogs hold a line that a driver
takes when it is built defaults the option from that driver's, so that the
line has one owner.

Hogs belong to the class, so every driver has them without doing anything:
the class takes them from the tree, as `entries` of `gpio.class.yaml`, and
each becomes a `PBL_GPIO_HOG_DEFINE()` next to its port, an entry of a
table in ROM that the port looks its own up in when it is initialized.
