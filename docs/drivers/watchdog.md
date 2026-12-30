# Watchdog

A hardware watchdog resets the system unless it is fed in time. The device
starts it when it comes up. The cause of the last reset comes from the
[reset cause](reset_cause.md) of the board.

Users include `include/pbl/drivers/watchdog.h`, where the watchdog is
opaque. Watchdog drivers include `include/pbl/drivers/watchdog/driver.h`,
which adds the watchdog structure, its operations and the class state and
initializer macros.

| | |
| --- | --- |
| Directory | `drivers/watchdog` |
| Headers | `pbl/drivers/watchdog.h`, `pbl/drivers/watchdog/driver.h` |
| Kconfig | `CONFIG_WATCHDOG`, enabled by the application |
| Role | `WATCHDOG` |
| API | {apidoc}`API reference <drivers_watchdog>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF5 | `nordic,nrf52832-wdt` | `CONFIG_WATCHDOG_NRF5` |
| SiFli SF32LB | `sifli,sf32lb57-iwdt`, `sifli,sf32lb52-wdt` | `CONFIG_WATCHDOG_SF32LB` |
| ST STM32 IWDG | `st,stm32-iwdg` | `CONFIG_WATCHDOG_STM32_IWDG` |
| QEMU Watchdog | `qemu,pebble-wdog` | `CONFIG_WATCHDOG_QEMU` |
| Raspberry Pi RP2350 | `raspberrypi,rp2350-watchdog` | `CONFIG_WATCHDOG_RP2350` |
