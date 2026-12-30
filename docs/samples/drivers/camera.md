# Camera: Frames

This sample captures thirty frames from the board's camera, the `CAMERA`
device, in the first of its modes whose frames fit the two buffers of the
sample, or the first of the format `CONFIG_SAMPLE_CAMERA_FORMAT` names. It
queues both, starts the camera and takes each frame as it
completes, queueing its buffer again: the camera fills one buffer while the
sample reads the other. Every ten frames it prints the frame rate, and
the size and the mean of the bytes of the last one. The mean follows the
light on the sensor: cover the lens and it drops.

`CONFIG_SAMPLE_CAMERA_DUMP` prints the last frame in hexadecimal, to look at
it on the host.

```{pebbleos-sample}
:path: samples/drivers/camera
:sources: src/main.c
:output:
```
