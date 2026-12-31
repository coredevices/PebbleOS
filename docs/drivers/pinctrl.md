# Pin control

A pin controller routes peripheral signals to pins and sets their pad options.
A consumer selects its default state, from the board, before using its
peripheral, its idle state, if any, while the peripheral is idle but still
powered, and its sleep state, if any, after powering it down. Selecting a
state the board does not give does nothing.

A controller may have a state of its own, its `pinctrl-0`, which it selects
when it is initialized: a hog, for pins no device configures, as the
unconnected pins of a board put in analog mode, where they do not leak. It may
also have the pins of devices whose driver may not be in the build: such a
controller comes up before the devices and GPIO ports whose pins it has, which
then take theirs.

Consumers and boards include `include/pbl/drivers/pinctrl.h`, which
has the pin states and where the controller is opaque. Controller drivers
include `include/pbl/drivers/pinctrl/driver.h`, which adds the controller
structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/pinctrl` |
| Headers | `pbl/drivers/pinctrl.h`, `pbl/drivers/pinctrl/driver.h` |
| Kconfig | `CONFIG_PINCTRL`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_pinctrl>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB52 pin controller | `sifli,sf32lb52-pinctrl` | `CONFIG_PINCTRL_SF32LB52` |
| SiFli SF32LB57 pin controller | `sifli,sf32lb57-pinctrl` | `CONFIG_PINCTRL_SF32LB57` |
| ST STM32 pin controller | `st,stm32g431-pinctrl`, `st,stm32h743-pinctrl`, `st,stm32l562-pinctrl` | `CONFIG_PINCTRL_STM32` |
| GigaDevice GD32 pin controller | `gd,gd32e507-pinctrl` | `CONFIG_PINCTRL_GD32_AFIO` |
