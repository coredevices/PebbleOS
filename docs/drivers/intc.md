# Interrupt controller

A secondary interrupt controller, such as a GPIO port or a peripheral that
funnels several sources into one SoC line, provides interrupt lines. A
consumer takes its line from the devicetree, requests it once, and enables it
while it wants interrupts. SoC lines themselves are bound at build time and
are not part of this class.

A controller of many lines may keep state only for the lines the devicetree
gives a consumer, to save memory: requesting any other line fails with
`-EINVAL`.

Consumers include `include/pbl/drivers/intc.h`, where the
controller is opaque. Controller drivers include
`include/pbl/drivers/intc/driver.h`, which adds the controller structure,
its operations and the calls only providers make, as `pbl_intc_dispatch()`.

| | |
| --- | --- |
| Directory | `drivers/intc` |
| Headers | `pbl/drivers/intc.h`, `pbl/drivers/intc/driver.h` |
| Kconfig | `CONFIG_INTC`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_intc>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| GPIO ports |  | {doc}`gpio` |
