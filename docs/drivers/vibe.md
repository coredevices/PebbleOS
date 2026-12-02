# Vibration motor

A vibration motor runs at a strength until stopped, with active braking and
calibration where the part has them.

Users include `include/pbl/drivers/vibe.h`, where the motor is opaque.
Motor drivers include `include/pbl/drivers/vibe/driver.h`, which adds the
motor structure, its operations and the class state and initializer macros.

| | |
| --- | --- |
| Directory | `drivers/vibe` |
| Headers | `pbl/drivers/vibe.h`, `pbl/drivers/vibe/driver.h` |
| Kconfig | `CONFIG_VIBE`, enabled by the application |
| Role | `VIBE` |
| Sample | {doc}`../samples/drivers/vibe` |
| API | {apidoc}`API reference <drivers_vibe>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Awinic AW86225 | `awinic,aw86225` | `CONFIG_VIBE_AW86225` |
| Awinic AW86233 | `awinic,aw86233` | `CONFIG_VIBE_AW8623X` |
| TI DRV2604 | `ti,drv2604` | `CONFIG_VIBE_DRV2604` |
| Simulator | — | `CONFIG_VIBE_SIM` |
