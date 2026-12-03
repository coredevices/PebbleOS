# Hardware spinlock

A hardware spinlock serializes processors that share registers or memory,
where an interrupt lock only serializes the code of one. A consumer takes its
lock from a devicetree `hwlocks` entry and holds it, with interrupts locked,
around the accesses it shares. Without an entry, taking it only locks
interrupts. Locks work before their controller is initialized, as for the pins
of an early console.

Consumers include `include/pbl/drivers/hwspinlock.h`, where the
controller is opaque. Controller drivers include
`include/pbl/drivers/hwspinlock/driver.h`, which adds the controller
structure and its operations.

| | |
| --- | --- |
| Directory | `drivers/hwspinlock` |
| Header | `pbl/drivers/hwspinlock.h`, `pbl/drivers/hwspinlock/driver.h` |
| Kconfig | `CONFIG_HWSPINLOCK`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_hwspinlock>` |

A holder keeps a lock for a few register accesses. A processor waiting for
longer than `CONFIG_HWSPINLOCK_TIMEOUT_US` gives up with `-ETIMEDOUT`: the
holder stopped with it.

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| STM32H7 hardware semaphores | `st,stm32-hwspinlock` | `CONFIG_HWSPINLOCK_STM32_HSEM` |

## Users

| Driver | Shares |
| --- | --- |
| STM32 pin controller and GPIO | Port registers and their routing to the EXTI in the SYSCFG, between the cores of an STM32H747 |
| STM32H7 EXTI | Triggers and masks of its lines, between the cores of an STM32H747 |
