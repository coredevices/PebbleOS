# Magnetometer calibration

This sample calibrates the magnetometer with the {doc}`magnetometer
calibration <../../libraries/magcal>` library while the device is turned
around by hand. A {doc}`sensing <../../subsystems/sensing>` client reads the
magnetometer at 20 Hz in nT, and its callback hands each sample, in µT, to
`pbl_magcal_add()`. Every 2 seconds the main thread takes the sensing lock,
which the callback runs with, to copy the calibration and print how many of
the 54 directions are covered, the model and how well it fits. After 30
seconds it prints the hard iron offset and, for a soft iron fit, the
correction.

Left on a desk, it covers a single direction and finds no calibration.
Turned slowly through every orientation, a hard iron fit comes once 12
directions are covered, and a soft iron fit from 30 when it fits clearly
better.

```{pebbleos-sample}
:path: samples/lib/magcal
:sources: src/main.c
:output:
```
