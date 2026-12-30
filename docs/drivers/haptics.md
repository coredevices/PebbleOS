# Haptics

A haptic actuator vibrates at an amplitude until turned off, or plays a
primitive: a short effect, such as a tick or a click, that the driver starts
and the hardware ends by itself. Its properties tell what it is and can do:
the kind of actuator, its resonant frequency, whether it takes an amplitude,
brakes when it stops and can be calibrated, and the primitives it has.

How a primitive is best driven depends on the actuator and on what it is
mounted in: how long it is driven for, and how hard, up to the
`amplitude_max` of the properties, which is above 100 when the actuator may
be overdriven for a few cycles. An actuator starts with the primitives of
`CONFIG_HAPTICS_TICK_US`, `CONFIG_HAPTICS_TICK_AMPLITUDE` and their click and
thud counterparts, whose defaults suit most actuators and which a board sets
to the ones tuned for it. `pbl_haptics_set_primitive()` sets one at run
time.

Calibration matches the driver to its actuator. Its result is a few bytes
the application persists and applies on later boots.

Patterns of pulses, pauses and primitives are played by the
[haptics player](../subsystems/haptics.md), which also stands in for the
primitives an actuator does not have.

Users include `include/pbl/drivers/haptics.h`, where the actuator is opaque.
Drivers include `include/pbl/drivers/haptics/driver.h`, which adds the
actuator structure, its operations and the class state and initializer
macros.

| | |
| --- | --- |
| Directory | `drivers/haptics` |
| Headers | `pbl/drivers/haptics.h`, `pbl/drivers/haptics/driver.h` |
| Kconfig | `CONFIG_HAPTICS`, enabled by the application |
| Role | `HAPTICS` |
| Sample | {doc}`../samples/drivers/haptics` |
| API | {apidoc}`API reference <drivers_haptics>` |

## Drivers

| Driver | Compatible | Kconfig | Primitives |
| --- | --- | --- | --- |
| Awinic AW86225 | `awinic,aw86225` | `CONFIG_HAPTICS_AW86225` | tick, click, thud |
| Awinic AW86233 | `awinic,aw86233` | `CONFIG_HAPTICS_AW8623X` | — |
| PWM vibrator | `pwm-vibrator` | `CONFIG_HAPTICS_PWM` | — |
| TI DRV2604 | `ti,drv2604` | `CONFIG_HAPTICS_DRV2604` | tick, click, thud |
| Simulator | — | `CONFIG_HAPTICS_SIM` | — |
