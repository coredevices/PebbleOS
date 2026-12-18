# MMC

An MMC host drives the bus of a memory card, an SD card in a slot or soldered
down: it sets the bus clock, width and power, sends commands and moves the
blocks of their data. The card protocol is not the host's: the driver of the
card behind it identifies the card, brings its bus up and turns reads and
writes into commands.

A command and its data are one request, which completes once the host has the
response and every block; the card may still be programming them, which its
driver waits for by polling its status. A driver claims the host for a
sequence of requests that must not be interleaved with another driver's, as
the application command that follows `APP_CMD`.

Users include `include/pbl/drivers/mmc.h`, where the host is opaque. Host
drivers include `include/pbl/drivers/mmc/driver.h`, which adds the host
structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/mmc` |
| Headers | `pbl/drivers/mmc.h`, `pbl/drivers/mmc/driver.h` |
| Kconfig | `CONFIG_MMC`, selected by the card drivers |
| API | {apidoc}`API reference <drivers_mmc>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB57 SDMMC | `sifli,sf32lb57-sdmmc` | `CONFIG_MMC_SF32LB57` |

The SF32LB57 SDMMC takes up to 127 blocks per request and a 1 or 4-bit bus,
clocked from HCLK. One DMA channel serves both directions.
