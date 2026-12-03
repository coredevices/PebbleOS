# MIPI DSI

A MIPI DSI host is the controller a panel is wired to over MIPI DSI. The
panel's driver attaches to it with its lanes, pixel format and mode, then sends
its commands through it, those of its power sequence and settings such as
brightness. A host in command mode is also the
{doc}`display bridge <display_bridge>` its display controller sends frames
through.

Panel drivers include `include/pbl/drivers/display/mipi_dsi.h`, where the host
is opaque. Host drivers include
`include/pbl/drivers/display/mipi_dsi/driver.h`, which adds the host
structure, its operations, the packets they send and the initializer macro.

| | |
| --- | --- |
| Directory | `drivers/display/mipi_dsi` |
| Headers | `pbl/drivers/display/mipi_dsi.h`, `pbl/drivers/display/mipi_dsi/driver.h` |
| Kconfig | `CONFIG_MIPI_DSI`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_mipi_dsi>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ST STM32 DSI host | `st,stm32-dsi` | `CONFIG_MIPI_DSI_STM32` |
