# Reboot mode

A reboot mode is a place that survives a restart, such as a cell of retained
memory, where the command of the restart is recorded for the next boot.
`pbl_reboot_cmd()` restarts with a command, e.g. `"recovery"`, and each reboot
mode records the magic number of the mode of that name, given by its
`mode-<name>` devicetree properties. A restart without a command records the
`normal` mode, if there is one. A command that names no mode, after its
spaces, commas and slashes become dashes, records nothing, nor does a mode
whose magic number is 0.

The device reads the recorded mode when it comes up, then clears it, so
`pbl_reboot_mode_get()` reports the mode of the last restart, and a later
reset that records none does not report it again.

Users include `include/pbl/drivers/reboot_mode.h`, where the reboot mode is
opaque. Reboot mode drivers include `include/pbl/drivers/reboot_mode/driver.h`,
which adds the reboot mode structure, its operations, the class state and
initializer macros, and the restart handler each instance registers.

| | |
| --- | --- |
| Directory | `drivers/reboot_mode` |
| Headers | `pbl/drivers/reboot_mode.h`, `pbl/drivers/reboot_mode/driver.h` |
| Kconfig | `CONFIG_REBOOT_MODE`, enabled by the application |
| Role | `REBOOT_MODE` |
| API | {apidoc}`API reference <drivers_reboot_mode>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| NVMEM, a cell of up to 4 bytes holding the magic number in little endian | `nvmem-reboot-mode` | `CONFIG_REBOOT_MODE_NVMEM` |
