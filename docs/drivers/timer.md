# System timer

The system timer drives the kernel's notion of time: a clock source, a
free-running counter the kernel reads, and a clock event device, which
interrupts after a given number of cycles for the next tick or timeout. One
device may provide both, and both keep running in every idle state. The SoC
selects the drivers of its timers.

The kernel uses `include/pbl/drivers/timer.h`, where the devices are
opaque. Timer drivers include `include/pbl/drivers/timer/driver.h`, which
adds the device structures, their operations, the class initializer macros
and the calls only drivers make, as `pbl_clockevent_handler()`.

| | |
| --- | --- |
| Directory | `drivers/timer` |
| Headers | `pbl/drivers/timer.h`, `pbl/drivers/timer/driver.h` |
| API | {apidoc}`API reference <drivers_timer>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Arm SysTick | — | `CONFIG_TIMER_ARM_SYSTICK` |
| QEMU | — | `CONFIG_TIMER_QEMU` |
| RISC-V machine timer | `sifive,clint0` | `CONFIG_TIMER_RISCV_MTIMER` |
| Nordic nRF5 RTC | — | `CONFIG_TIMER_NRF5_RTC` |
| SiFli SF32LB LPTIM | — | `CONFIG_TIMER_SF32LB_LPTIM` |
| ST STM32 LPTIM | — | `CONFIG_TIMER_STM32_LPTIM` |
| GigaDevice GD32 TIMER | `gd,gd32e507-timer` | `CONFIG_TIMER_GD32_TIMER` |
| POSIX | — | `CONFIG_TIMER_POSIX` |
