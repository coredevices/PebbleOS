# Camera

A camera captures frames into buffers owned by its user: an interface
receiving the frames of an {doc}`image sensor <camera_sensor>`, as a parallel
video port. It captures in one mode at a time, a frame size and a pixel
format among those it lists, set while it is stopped.

A started camera fills the buffers queued to it, a frame each and in the
order they were queued, and hands each back once its frame is complete.
Without a buffer it drops frames until one is queued, so a user that works
on a frame while the next is captured queues two buffers or more. A queued
buffer belongs to the camera until it is dequeued, or until the camera stops
or fails to start, which hands every buffer back. A frame carries the time it
completed at, which tells the frames dropped before it. The data of a buffer
is aligned to `PBL_CAMERA_BUFFER_ALIGN`, for the cameras that fill it by DMA.
A camera that can no longer capture gives its error to the user waiting for
a frame, until it is stopped.

Users include `include/pbl/drivers/camera.h`, where the camera is opaque.
Camera drivers include `include/pbl/drivers/camera/driver.h`, which adds the
camera structure, its operations and the calls that take and hand back
buffers.

| | |
| --- | --- |
| Directory | `drivers/camera` |
| Headers | `pbl/drivers/camera.h`, `pbl/drivers/camera/driver.h` |
| Kconfig | `CONFIG_CAMERA`, enabled by the application |
| Role | `CAMERA` |
| Sample | {doc}`../samples/drivers/camera` |
| API | {apidoc}`API reference <drivers_camera>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB57 DCMI | `sifli,sf32lb57-dcmi` | `CONFIG_CAMERA_SF32LB57_DCMI` |

The SF32LB57 DCMI captures from the image sensor on its 8-bit parallel bus,
in the modes of the sensor whose frames are a multiple of 64 bytes, and in
its JPEG ones, whose frames end with the vertical synchronization. Its DMA
channel is one with a FIFO, 0 or 1 of GPDMA1. An overrun, a synchronization
error or a JPEG frame larger than its buffer resets the interface, which then
captures the next whole frame into the same buffer, or fails the camera if it
does not restart.

## Pixel formats

| Format | Bits per pixel | Pixels |
| --- | --- | --- |
| `RGB565`, `RGB565_BE` | 16 | 5 bits of red, 6 of green and 5 of blue, little- or big-endian |
| `YUYV`, `YVYU`, `UYVY`, `VYUY` | 16 | A luma per pixel, a pair of chromas per two pixels, in the order of the name |
| `JPEG` | | A JPEG picture per frame, compressed by the sensor |

Rows of pixels follow each other without padding, the top one first.
`pbl_camera_frame_size()` gives the bytes of a frame.

A JPEG frame takes the bytes its picture compresses to, which `bytesused`
tells, and `pbl_camera_frame_size()` gives a byte per pixel for it: more than
a frame takes but at the highest qualities. A buffer may be smaller than
that, and a frame that does not fit its buffer is dropped.
