# Flash

A flash is addressed by offsets from its first byte. Writes only clear bits,
so a range is erased first; the class erases with as few sector and
subsector erases as it can, skipping blank ones. `drivers/flash/README.md`
describes the class core, its coredump mode, which relies on no OS service,
and how NOR parts are described.

Users include `include/pbl/drivers/flash.h`, where the flash is opaque.
Flash drivers include `include/pbl/drivers/flash/driver.h`, which adds the
flash structure, its operations and the calls only drivers make, as
`pbl_flash_set_map()`.

| | |
| --- | --- |
| Directory | `drivers/flash` |
| Headers | `pbl/drivers/flash.h`, `pbl/drivers/flash/driver.h` |
| Kconfig | `CONFIG_FLASH`, enabled by the application |
| Role | `FLASH` |
| Sample | {doc}`../samples/drivers/flash` |
| API | {apidoc}`API reference <drivers_flash>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SPI NOR | `jedec,spi-nor` | `CONFIG_FLASH_SPI_NOR` |
| QEMU External Flash | `qemu,pebble-extflash` | `CONFIG_FLASH_QEMU` |
| POSIX External Flash | — | `CONFIG_FLASH_POSIX` |
| Spansion S29VS | `spansion,s29vs128r` | `CONFIG_FLASH_S29VS` |
