# USB: Video

This sample is a USB camera: it gives the board's camera, the `CAMERA`
device, to the video function, which offers the host its uncompressed modes
whose frames fit `CONFIG_SAMPLE_MAX_FRAME_SIZE` bytes and its JPEG ones. The host captures from it as
from any webcam; the camera only runs meanwhile.

Connect the board's USB device port to a computer and open the camera
`PebbleOS camera` in an application that captures video. On macOS,
`system_profiler SPCameraDataType` lists it.

```{pebbleos-sample}
:path: samples/subsys/usb/uvc
:sources: src/main.c
:output:
```
