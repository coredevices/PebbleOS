# Haptics: Pulses and primitives

This sample vibrates the haptic actuator three times, at a lower amplitude
each time. Then it plays each primitive the driver has, such as a tick or a
click, and prints how long it takes.

On a device, feel the pulses get weaker and the primitives end sharply. The
emulator's simulated actuator has no primitives.

```{pebbleos-sample}
:path: samples/drivers/haptics
:sources: src/main.c
:output:
```
