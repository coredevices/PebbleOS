# RTC

An RTC counts UTC time in seconds on its own, through resets and, with a
backup supply, power loss. The kernel keeps the running wall clock, set from
the RTC at boot.

Users include `include/pbl/drivers/rtc.h`, where the RTC is opaque. RTC
drivers include `include/pbl/drivers/rtc/driver.h`, which adds the RTC
structure, its operations and the class initializer macro.

| | |
| --- | --- |
| Directory | `drivers/rtc` |
| Headers | `pbl/drivers/rtc.h`, `pbl/drivers/rtc/driver.h` |
| Kconfig | `CONFIG_RTC`, enabled by the application |
| Role | `RTC` |
| Sample | {doc}`../samples/drivers/rtc` |
| API | {apidoc}`API reference <drivers_rtc>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Retained memory | — | `CONFIG_RTC_RETAINED` |
| GigaDevice GD32E507 | `gd,gd32e507-rtc` | `CONFIG_RTC_GD32E507` |
| SiFli SF32LB | `sifli,sf32lb52-rtc` | `CONFIG_RTC_SF32LB` |
| SiFli SF32LB | `sifli,sf32lb57-rtc` | `CONFIG_RTC_SF32LB` |
| Raspberry Pi RP2350 | `raspberrypi,rp2350-rtc` | `CONFIG_RTC_RP2350` |
| QEMU RTC | `qemu,pebble-rtc` | `CONFIG_RTC_QEMU` |
| POSIX RTC | — | `CONFIG_RTC_POSIX` |
