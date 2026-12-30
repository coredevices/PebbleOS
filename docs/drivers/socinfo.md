# SoC information

SoC information reports facts about the SoC, such as its unique ID. It is a
device of the block that holds the ID, next to the nvmem driver of that block,
and reads the cell named `unique-id` in the block's layout:

```
efuse: efuse@5000c000 {
	compatible = "sifli,sf32lb52-efuse";
	...
	nvmem-layout {
		compatible = "fixed-layout";
		...
		unique-id@0 {
			reg = <0x0 0x10>;
		};
	};
};
```

Users include `include/pbl/drivers/socinfo.h`, where the device is opaque.
`include/pbl/drivers/socinfo/driver.h` adds the device structure and the
macro defining it, for the class and its devicetree instances.

| | |
| --- | --- |
| Directory | `drivers/socinfo` |
| Headers | `pbl/drivers/socinfo.h`, `pbl/drivers/socinfo/driver.h` |
| Kconfig | `CONFIG_SOCINFO`, selected by the code that uses it |
| Role | `SOCINFO` |
| API | {apidoc}`API reference <drivers_socinfo>` |

## Blocks

| SoC | Block | Compatible |
| --- | --- | --- |
| Nordic nRF52832, nRF52840 | FICR | `nordic,nrf52832-ficr` |
| Nordic nRF54L15, nRF54LM20A | FICR | `nordic,nrf54l15-ficr` |
| SiFli SF32LB52, SF32LB57 | eFuse | `sifli,sf32lb52-efuse`, `sifli,sf32lb57-efuse` |
| ST STM32H7 | System memory | `st,stm32f4-otp` |
