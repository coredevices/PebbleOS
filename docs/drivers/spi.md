# SPI

An SPI bus carries full-duplex transfers to peripherals, with the chip select
asserted throughout.

Consumers include `include/pbl/drivers/spi.h`, which holds the bus, the
`struct pbl_spi_dev` they embed and the transfer calls. Bus drivers include
`include/pbl/drivers/spi/driver.h`, which adds the bus operations and state,
the class state and initializer macros and the calls only drivers make, as
`pbl_spi_bus_complete()`.

| | |
| --- | --- |
| Directory | `drivers/spi` |
| Headers | `pbl/drivers/spi.h`, `pbl/drivers/spi/driver.h` |
| Kconfig | `CONFIG_SPI`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_spi>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Arm PL022 SPI Controller | `arm,pl022` | `CONFIG_SPI_PL022` |
| Nordic nRF5 SPI Controller | `nordic,nrf52832-spim` | `CONFIG_SPI_NRF5` |
| Nordic nRF54L SPI Controller | `nordic,nrf54l15-spim` | `CONFIG_SPI_NRF54L` |
| GigaDevice GD32E507 SPI Controller | `gd,gd32e507-spi` | `CONFIG_SPI_STM32F4` |
| Qorvo PAC55XX USART | `qorvo,pac55723-spi` | `CONFIG_SPI_PAC55XX` |
| SiFli SF32LB SPI Controller | `sifli,sf32lb52-spi`, `sifli,sf32lb57-spi` | `CONFIG_SPI_SF32LB` |
| ST STM32 SPI Controller | `st,stm32f4-spi`, `st,stm32f7-spi` | `CONFIG_SPI_STM32F4` |
