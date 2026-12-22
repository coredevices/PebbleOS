# GPU

A GPU draws into pixel buffers owned by the caller: it fills rectangles and
blits buffers, converting formats, blending and, where the hardware can,
rotating and scaling. It refuses what it cannot do before drawing anything,
for the caller to draw it in software.

Users include `include/pbl/drivers/gpu.h`, where the GPU is opaque. GPU
drivers include `include/pbl/drivers/gpu/driver.h`, which adds the GPU
structure, its operations, the class state and initializer macros and the
job completion report.

| | |
| --- | --- |
| Directory | `drivers/gpu` |
| Headers | `pbl/drivers/gpu.h`, `pbl/drivers/gpu/driver.h` |
| Kconfig | `CONFIG_GPU`, enabled by the application |
| Role | `GPU` |
| Sample | {doc}`../samples/drivers/gpu` |
| API | {apidoc}`API reference <drivers_gpu>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB ePIC | `sifli,sf32lb52-epic`, `sifli,sf32lb57-epic` | `CONFIG_GPU_SF32LB_EPIC` |
