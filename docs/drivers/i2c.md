# I2C

An I2C bus carries transfers to peripherals, each a list of read and write
messages sent as one transaction. Transfers block the caller and are
serialized per bus.

A bus may turn off between transfers, its supply and pins included. A
transfer that blocks turns it on by itself; a user that queues transfers, or
makes many in a row, holds it on with `pbl_i2c_get()` and `pbl_i2c_put()`.

Consumers include `include/pbl/drivers/i2c.h`, which holds the bus, the
`struct pbl_i2c_dev` they embed and the transfer calls. Bus drivers include
`include/pbl/drivers/i2c/driver.h`, which adds the bus operations and state,
the class state and initializer macros and the calls only drivers make, as
`pbl_i2c_bus_complete()`.

| | |
| --- | --- |
| Directory | `drivers/i2c` |
| Headers | `pbl/drivers/i2c.h`, `pbl/drivers/i2c/driver.h` |
| Kconfig | `CONFIG_I2C`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_i2c>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| GigaDevice GD32E507 I2C Controller | `gd,gd32e507-i2c` | `CONFIG_I2C_STM32F4` |
| Nordic nRF5 I2C Controller | `nordic,nrf52832-twim` | `CONFIG_I2C_NRF5` |
| SiFli SF32LB I2C Controller | `sifli,sf32lb52-i2c` | `CONFIG_I2C_SF32LB` |
| Synopsys DesignWare APB I2C | `snps,designware-i2c` | `CONFIG_I2C_DW` |
