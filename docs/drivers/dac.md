# DAC

A digital-to-analog converter sets the voltage of its channels, in
microvolts, which hold until the next write. A consumer takes its channel
from the `io-channels` property of its devicetree node.

Consumers include `include/pbl/drivers/dac.h`, where the DAC is opaque. DAC
drivers include `include/pbl/drivers/dac/driver.h`, which adds the DAC
structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/dac` |
| Header | `pbl/drivers/dac.h`, `pbl/drivers/dac/driver.h` |
| Kconfig | `CONFIG_DAC`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_dac>` |

The `dac` shell command (`CONFIG_DAC_SHELL`) lists the DACs and sets a
channel.

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ST STM32L5 DAC | `st,stm32-dac`, in an `st,stm32l5-dac-core` | `CONFIG_DAC_STM32L5` |
