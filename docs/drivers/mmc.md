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

A host tells whether a card is in its slot from its card detect pin,
`cd-gpios`, which the class watches and debounces for `cd-debounce-delay-ms`,
or from the controller itself; the driver of the card hears of the changes. A
host with `broken-cd` cannot tell, or has a pin that is only read, as is one
that cannot interrupt: the driver of the card then looks for one every
second. A `non-removable` card is only looked for at boot.

Users include `include/pbl/drivers/mmc.h`, where the host is opaque. Host
drivers include `include/pbl/drivers/mmc/driver.h`, which adds the host
structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/mmc` |
| Headers | `pbl/drivers/mmc.h`, `pbl/drivers/mmc/driver.h` |
| Kconfig | `CONFIG_MMC`, enabled by the application |
| API | {apidoc}`API reference <drivers_mmc>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ARM PL18x MMCI (ST SDMMC) | `arm,pl18x` | `CONFIG_MMC_PL18X` |
| SDHCI (SiFli SF32LB58) | `sifli,sf32lb58-sdhci` | `CONFIG_MMC_SDHCI` |
| SiFli SF32LB57 SDMMC | `sifli,sf32lb57-sdmmc` | `CONFIG_MMC_SF32LB57` |

The SF32LB57 SDMMC takes up to 127 blocks per request and a 1 or 4-bit bus,
clocked from HCLK. One DMA channel serves both directions.

The PL18x driver handles the ST SDMMC variant of the PrimeCell MMCI, which the
`arm,primecell-periphid` property selects. It moves up to 255 blocks per
request with the internal DMA of the controller, on a 1, 4 or 8-bit bus, and
waits for the end of the busy signal after R1b responses.

The SDHCI driver handles controllers of version 3.00 of the interface and
later. It moves up to 1024 blocks per request with the DMA of the controller,
on a 1, 4 or 8-bit bus, clocked from the base clock divided by 2 or more.
