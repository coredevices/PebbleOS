# Remote processor

A remote processor runs its own firmware, which its driver boots and halts.
Clients reach that firmware through resources such as mailbox channels and
shared memory.

Clients include `include/pbl/drivers/remoteproc.h`, where the processor
is opaque. Remote processor drivers include
`include/pbl/drivers/remoteproc/driver.h`, which adds the processor
structure, its operations, the class state and initializer macros and
`pbl_rproc_auto_boot()`.

| | |
| --- | --- |
| Directory | `drivers/remoteproc` |
| Headers | `pbl/drivers/remoteproc.h`, `pbl/drivers/remoteproc/driver.h` |
| Kconfig | `CONFIG_REMOTEPROC`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_remoteproc>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB LCPU | `sifli,sf32lb57-lcpu`, `sifli,sf32lb52-lcpu` | `CONFIG_REMOTEPROC_SF32LB` |
| STM32H7 Cortex-M4 | `st,stm32h747-m4` | `CONFIG_REMOTEPROC_STM32H7_CM4` |
