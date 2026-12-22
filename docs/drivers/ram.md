# RAM

A RAM device is memory outside the SoC's own, mapped at an address its driver
finds out. Its contents are only kept while it has users: the first powers
it on, and once the last is gone the next deep sleep powers it off.

Users include `include/pbl/drivers/ram.h`, where the device is opaque. RAM
drivers include `include/pbl/drivers/ram/driver.h`, which adds the device
structure, its operations and the class state and initializer macros.

| | |
| --- | --- |
| Directory | `drivers/ram` |
| Headers | `pbl/drivers/ram.h`, `pbl/drivers/ram/driver.h` |
| Kconfig | `CONFIG_RAM`, enabled by the application |
| Role | `RAM` |
| Sample | {doc}`../samples/drivers/ram` |
| API | {apidoc}`API reference <drivers_ram>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| HyperRAM | `cypress,hyperram` | `CONFIG_RAM_HYPERRAM` |
| Xccela PSRAM | `apmemory,xccela-psram` | `CONFIG_RAM_XCCELA_PSRAM` |
| QEMU PSRAM | `qemu,pebble-psram` | `CONFIG_RAM_QEMU` |
