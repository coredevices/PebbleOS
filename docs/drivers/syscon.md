# System controller

A system controller is a block of registers that drivers of other blocks
reach through a reference in their node, such as `sifli,pmuc = <&pmuc>`, to
set the bits that concern them. Updates of a register are atomic with respect
to each other.

| | |
| --- | --- |
| Directory | `drivers/syscon` |
| Header | `pbl/drivers/syscon.h` |
| Kconfig | `CONFIG_SYSCON`, selected by the drivers that need it |
| API | {apidoc}`API reference <drivers_syscon>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Memory-mapped | `syscon`, `sifli,sf32lb52-pmuc`, `sifli,sf32lb57-pmuc` | `CONFIG_SYSCON_MMIO` |
