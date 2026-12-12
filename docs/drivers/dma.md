# DMA

A DMA controller moves data between memory and peripherals over numbered
channels. A consumer takes its channel from a devicetree `dmas` entry, sets
the peripheral side up once, and runs one transfer at a time.

Consumers include `include/pbl/drivers/dma.h`, where the
controller is opaque. Controller drivers include
`include/pbl/drivers/dma/driver.h`, which adds the controller structure,
its operations and the calls only providers make, as `pbl_dma_complete()`.

| | |
| --- | --- |
| Directory | `drivers/dma` |
| Header | `pbl/drivers/dma.h`, `pbl/drivers/dma/driver.h` |
| Kconfig | `CONFIG_DMA`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_dma>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Raspberry Pi RP2350 DMA controller | `raspberrypi,rp2350-dma` | `CONFIG_DMA_RP2350` |
| SiFli SF32LB DMA controller | `sifli,sf32lb57-gpdma`, `sifli,sf32lb52-dmac` | `CONFIG_DMA_SF32LB` |
| ST STM32 BDMA and DMAMUX | `st,stm32h7-dmamux`, behind `st,stm32h7-bdma` or `st,stm32g4-dma` | `CONFIG_DMA_STM32_BDMA` |
