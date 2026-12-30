# Haptics player

`subsys/haptics/` plays patterns on a haptic actuator of the
[haptics class](../drivers/haptics.md). Its public API is
`include/pbl/haptics/player.h`, enabled with `CONFIG_HAPTICS_PLAYER`.

## Patterns

A pattern is an array of `struct pbl_haptics_step`, each one of:

- `PBL_HAPTICS_STEP_ON(amplitude, duration_ms)`: vibrate at an amplitude for
  a time.
- `PBL_HAPTICS_STEP_PAUSE(duration_ms)`: stay off for a time.
- `PBL_HAPTICS_STEP_PRIMITIVE(primitive, scale)`: play a primitive, for the
  time the driver says it takes.

Consecutive steps vibrating at different amplitudes change the amplitude
without stopping the actuator. The actuator is turned off when the pattern
ends.

## Players

A `struct pbl_haptics_player` is owned by the code using it and plays one
pattern at a time on its actuator. `pbl_haptics_player_play()` starts a
pattern, replacing the one playing, and `pbl_haptics_player_stop()` stops it.
The steps are not copied: they stay valid until the pattern ends or is
stopped.

Steps run on the high priority system work queue. Each one is due at a time
counted from the start of the pattern, so a step that starts late does not
delay the ones after it.

A listener is told when the actuator starts, stops or changes amplitude, and
when the pattern plays to its end.

## Primitives

A primitive the actuator has is started with `pbl_haptics_play()` and timed
by the hardware. One it does not have is played as a pulse instead: 20 ms
for a tick, 40 ms for a click and 80 ms for a thud, at the scale of the
step.
