# Mailbox

A mailbox controller passes messages, or just doorbells, between processors
over channels. A consumer takes its channel from a devicetree `mboxes` entry.

Consumers include `include/pbl/drivers/mbox.h`, where the
controller is opaque. Controller drivers include
`include/pbl/drivers/mbox/driver.h`, which adds the controller structure,
its operations and the calls only providers make, as
`pbl_mbox_chan_received()` and `pbl_mbox_chan_txdone()`.

| | |
| --- | --- |
| Directory | `drivers/mbox` |
| Header | `pbl/drivers/mbox.h`, `pbl/drivers/mbox/driver.h` |
| Kconfig | `CONFIG_MBOX`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_mbox>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB mailbox | `sifli,sf32lb52-mailbox` | `CONFIG_MBOX_SF32LB` |
| STM32H7 hardware semaphores | `st,stm32-hwspinlock` | `CONFIG_MBOX_STM32_HSEM` |
