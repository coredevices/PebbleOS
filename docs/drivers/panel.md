# Panel

A panel is the glass behind a display controller: it owns its supplies and
drive signals, and describes the timing and bus format the controller has to
generate. The controller brings it up and down in steps around its own.

Display controllers include `include/pbl/drivers/display/panel.h`, where the
panel is opaque and read through `pbl_panel_get_props()`. Panel drivers
include `include/pbl/drivers/display/panel/driver.h`, which adds the panel
structure, its operations and the initializer macro.

| | |
| --- | --- |
| Directory | `drivers/display/panel` |
| Headers | `pbl/drivers/display/panel.h`, `pbl/drivers/display/panel/driver.h` |
| Kconfig | `CONFIG_PANEL`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_panel>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Memory-in-pixel panels | `sharp,ls013b7dd02`, `sharp,ls015b7dd01`, `jdi,lpm015m135a` | `CONFIG_PANEL_JDI_MIP` |
| ChipOne CO5300 AMOLED panels | `chipone,co5300` | `CONFIG_PANEL_CO5300` |
| Orise Tech OTM8009A | `orisetech,otm8009a` | `CONFIG_PANEL_OTM8009A` |
| Sitronix ST7789 TFT panels | `sitronix,st7789h2` | `CONFIG_PANEL_ST7789` |
