# Non-volatile memory

A non-volatile memory, such as eFuses, holds small data the rest of the system
reads, as a flat byte address space. A consumer takes a named cell from a
devicetree `nvmem-cells` entry. The unique ID of the SoC is the cell of the
`soc_uid` role, `SOC_UID`, for the SoCs that have one.

| | |
| --- | --- |
| Directory | `drivers/nvmem` |
| Header | `pbl/drivers/nvmem.h` |
| Kconfig | `CONFIG_NVMEM`, selected by the drivers and code that use it |
| Role | `SOC_UID`, needed by `CONFIG_NVMEM_SOC_UID` |
| API | {apidoc}`API reference <drivers_nvmem>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF FICR | `nordic,nrf52832-ficr`, `nordic,nrf54l15-ficr` | `CONFIG_NVMEM_NRF_FICR` |
| SiFli SF32LB eFuse | `sifli,sf32lb57-efuse`, `sifli,sf32lb52-efuse` | `CONFIG_NVMEM_SF32LB` |
| STM32 factory data | `st,stm32f4-otp` | `CONFIG_NVMEM_STM32_ROMEM` |
