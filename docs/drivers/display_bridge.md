# Display bridge

A display bridge is what a display controller sends its pixels through on the
way to the panel, found at the output port of the controller, as a MIPI DSI
host. To a panel with its own frame memory, the controller has the bridge send
a frame on each refresh, timed by the tearing effect of the panel, which the
bridge reports.

Display controllers include `include/pbl/drivers/display/bridge.h`, where
the bridge is opaque. Bridge drivers include
`include/pbl/drivers/display/bridge/driver.h`, which adds the bridge
structure, its operations and the initializer macro.

| | |
| --- | --- |
| Directory | `drivers/display/bridge` |
| Headers | `pbl/drivers/display/bridge.h`, `pbl/drivers/display/bridge/driver.h` |
| Kconfig | `CONFIG_DISPLAY_BRIDGE`, selected by the drivers that use it |
| API | {apidoc}`API reference <drivers_display_bridge>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ST STM32 DSI host | `st,stm32-dsi` | `CONFIG_MIPI_DSI_STM32` |
