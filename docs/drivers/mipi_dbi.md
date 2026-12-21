# MIPI DBI

A MIPI DBI host is the controller a panel with its own frame memory is wired
to. The panel's driver sends its commands through it, those of its power
sequence and settings such as brightness, and the host sends the pixels.

Panel drivers include `include/pbl/drivers/display/mipi_dbi.h`, where the host
is opaque. Host drivers include
`include/pbl/drivers/display/mipi_dbi/driver.h`, which adds the host
structure, its operations and the initializer macro.

| | |
| --- | --- |
| Directory | `drivers/display/mipi_dbi` |
| Headers | `pbl/drivers/display/mipi_dbi.h`, `pbl/drivers/display/mipi_dbi/driver.h` |
| Kconfig | `CONFIG_MIPI_DBI`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_mipi_dbi>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB57 LCD controller | `sifli,sf32lb57-lcdc`, `sifli,sf32lb52-lcdc` on quad SPI | `CONFIG_DISPLAY_SF32LB57_LCDC` |
| Memory-mapped MIPI DBI | `sitronix,st7789h2` | `CONFIG_DISPLAY_MIPI_DBI_MMIO` |
