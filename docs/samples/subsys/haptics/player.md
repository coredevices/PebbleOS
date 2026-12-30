# Haptics: Player

This sample plays a pattern with the
{doc}`haptics player <../../../subsystems/haptics>`: two clicks, a thud, then
a pulse that fades out in two steps. The player times the steps, and its
listener prints each change of amplitude and reports when the pattern ends.

On a device, feel the two clicks, the heavier thud and the pulse getting
weaker. An actuator without primitives, such as the emulator's, gets a short
pulse in place of each click and thud.

```{pebbleos-sample}
:path: samples/subsys/haptics/player
:sources: src/main.c
:output:
```
