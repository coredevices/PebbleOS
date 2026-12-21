# Display

A display scans a framebuffer owned by the caller out to a panel: a
controller driving its panel, or a panel with its own memory on a bus. An
update sends a range of rows; the panel's mounting rotation is part of the
display.

A caller without the memory for a whole frame draws an area at a time in a
buffer that only holds that area, and sends each with
`pbl_display_write()`. A display whose driver takes areas by themselves
accepts them, as `pbl_display_takes_areas()` tells; the others return
`-ENOTSUP`.

Users include `include/pbl/drivers/display.h`, where the display is
opaque. Display drivers include `include/pbl/drivers/display/driver.h`,
which adds the display structure, its operations, the class state and
initializer macros and the completion report.

| | |
| --- | --- |
| Directory | `drivers/display` |
| Headers | `pbl/drivers/display.h`, `pbl/drivers/display/driver.h` |
| Kconfig | `CONFIG_DISPLAY`, enabled by the application |
| Role | `DISPLAY` |
| Sample | {doc}`../samples/drivers/display` |
| API | {apidoc}`API reference <drivers_display>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB LCD controller | `sifli,sf32lb52-lcdc`, JDI parallel | `CONFIG_DISPLAY_SF32LB_LCDC` |
| SiFli SF32LB57 LCD controller | `sifli,sf32lb57-lcdc`, `sifli,sf32lb52-lcdc` on quad SPI | `CONFIG_DISPLAY_SF32LB57_LCDC` |
| Memory-mapped MIPI DBI, for panels with frame memory on a memory bus | `sitronix,st7789h2` | `CONFIG_DISPLAY_MIPI_DBI_MMIO` |
| ST STM32 LTDC | `st,stm32-ltdc` | `CONFIG_DISPLAY_STM32_LTDC` |
| Sharp memory LCDs | `sharp,ls010b7dh04`, `sharp,ls011b7dh03`, `sharp,ls012b7dd01`, `sharp,ls013b7dh01`, `sharp,ls013b7dh03`, `sharp,ls013b7dh05`, `sharp,ls027b7dh01`, `sharp,ls027b7dh01a`, `sharp,ls044q7dh01` | `CONFIG_DISPLAY_SHARP_MEMORY` |
| ILITEK ILI9320, on a memory bus | `ilitek,ili9320` | `CONFIG_DISPLAY_ILI9320` |
| QEMU Framebuffer Display | `qemu,pebble-display` | `CONFIG_DISPLAY_QEMU` |
| SDL window | — | `CONFIG_DISPLAY_SDL` |

## Pixel formats

A display has one pixel format, which its framebuffer is in:

| Format | Bits per pixel | Pixels |
| --- | --- | --- |
| `MONO` | 1 | Black or white |
| `L2`, `L4`, `L8` | 2, 4, 8 | Gray |
| `XRGB1111` | 4 | 1 bit of red, green and blue |
| `XRGB2222` | 8 | 2 bits of red, green and blue |
| `I8` | 8 | An index into a palette of 256 colors |
| `RGB565`, `RGB565_BE` | 16 | 5 bits of red, 6 of green and 5 of blue, little- or big-endian |
| `RGB888` | 24 | 8 bits of red, green and blue |
| `XRGB8888` | 32 | 8 bits of red, green and blue |

Pixels smaller than a byte start from its least significant bits, and
every row starts at a byte. `pbl_display_format_pitch()` gives the bytes of
a row and `pbl_display_set_palette()` sets the colors of an `I8` display.
The QEMU display takes any of them, picked with `CONFIG_DISPLAY_QEMU_FORMAT_<FORMAT>`.
