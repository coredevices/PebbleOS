Flash Drivers
-------------

Flash is a device class, `struct pbl_flash` in `include/pbl/drivers/flash/driver.h`.
The class core in `flash.c` serializes access, enforces the protected range,
runs erases (blocking or asynchronous, suspended around reads and writes) and
has a coredump mode that relies on no OS service. Drivers only move data and
start erases through `struct pbl_flash_ops`.

The board defines its flash with the `PBL_FLASH_*_DEFINE()` macro of its driver
and exports it as `FLASH`. NOR parts are described in `nor.h` and defined in
their own file. The devicetree only says the flash is a `jedec,spi-nor`: the
driver identifies the part by its JEDEC ID among the parts the build links in,
the `FLASH_SPI_NOR_<PART>` options the board enables for the parts it can be
fitted with.

Real hardware runs the SPI NOR driver, `spi_nor.c`, over a SPI memory
controller (`drivers/spi/mem`): the controller only runs command, address,
dummy and data operations, and maps reads, while the NOR protocol (SFDP, 4-byte
addressing, quad enable, suspend, deep power-down, OTP) lives in the NOR driver.
The OTP area is the part's security registers; `otp.c` exposes it as a linear
range, and boards name the cells they keep factory data in.

Memories that write any data over any data, as the RRAM of the nRF54L
(`nrf_rramc.c`), set `PBL_FLASH_NO_ERASE`. Erasing one fills the range with
the erased value, for code that needs to find it blank; code that erases only
to write again checks `pbl_flash_needs_erase()`. The RRAM driver programs
through the controller's write buffer, in timeslots of the radio scheduler
when the MPSL runs, since the CPU cannot read the RRAM while it programs and
the radio interrupts run from it.
