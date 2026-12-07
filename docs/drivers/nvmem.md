# Non-volatile memory

A non-volatile memory holds small data the rest of the system reads, such as
eFuses, or keeps across resets, such as backup registers, as a flat byte
address space. A consumer takes a named cell from a devicetree `nvmem-cells`
entry, or defines it in C with `PBL_NVMEM_CELL()`.

The memory that survives a reset is the `retained` role, `RETAINED`. Its users
each own a cell of it, at an offset of their own configuration; the memory
gives the data no meaning.

The drivers of memories that survive a reset mark their devices early (see
{ref}`device-model-init`), so they work from reset on: a fault in the init of
another device is recorded.

Consumers include `include/pbl/drivers/nvmem.h`, where the memory
is opaque. Memory drivers include `include/pbl/drivers/nvmem/driver.h`,
which adds the memory structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/nvmem` |
| Header | `pbl/drivers/nvmem.h`, `pbl/drivers/nvmem/driver.h` |
| Kconfig | `CONFIG_NVMEM`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_nvmem>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| POSIX retained words | — | `CONFIG_NVMEM_POSIX` |
| Reserved memory | `coredevices,bootloader-retained`, `nvmem-rmem` | `CONFIG_NVMEM_RMEM` |
| RTC backup registers | `sifli,sf32lb52-rtc`, `qemu,pebble-rtc` | `CONFIG_NVMEM_RTC_BACKUP` |
| Nordic nRF FICR | `nordic,nrf52832-ficr`, `nordic,nrf54l15-ficr` | `CONFIG_NVMEM_NRF_FICR` |
| SiFli SF32LB eFuse | `sifli,sf32lb57-efuse`, `sifli,sf32lb52-efuse` | `CONFIG_NVMEM_SF32LB` |
| STM32 factory data | `st,stm32f4-otp` | `CONFIG_NVMEM_STM32_ROMEM` |
