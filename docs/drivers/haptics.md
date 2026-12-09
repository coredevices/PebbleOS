# Vibration motor

A vibration motor runs at a strength until stopped, with active braking and
calibration where the part has them.

Users include `include/pbl/drivers/haptics.h`, where the motor is opaque.
Motor drivers include `include/pbl/drivers/haptics/driver.h`, which adds the
motor structure, its operations and the class state and initializer macros.

| | |
| --- | --- |
| Directory | `drivers/haptics` |
| Headers | `pbl/drivers/haptics.h`, `pbl/drivers/haptics/driver.h` |
| Kconfig | `CONFIG_HAPTICS`, enabled by the application |
| Role | `HAPTICS` |
| Sample | {doc}`../samples/drivers/haptics` |
| API | {apidoc}`API reference <drivers_haptics>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Awinic AW86225 | `awinic,aw86225` | `CONFIG_HAPTICS_AW86225` |
| Awinic AW86233 | `awinic,aw86233` | `CONFIG_HAPTICS_AW8623X` |
| TI DRV2604 | `ti,drv2604` | `CONFIG_HAPTICS_DRV2604` |
| Simulator | — | `CONFIG_HAPTICS_SIM` |
