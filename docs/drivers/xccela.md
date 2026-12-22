# Xccela bus

An Xccela bus controller drives one Xccela memory and maps it. The driver of
the memory reaches its mode registers and sets the bus up through this class,
without knowing the controller.

Memory drivers include `include/pbl/drivers/xccela.h`, which holds the
controller and the calls on it. Controller drivers include
`include/pbl/drivers/xccela/driver.h`, which adds the controller operations
and its initializer macro.

| | |
| --- | --- |
| Directory | `drivers/xccela` |
| Headers | `pbl/drivers/xccela.h`, `pbl/drivers/xccela/driver.h` |
| Kconfig | `CONFIG_XCCELA`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_xccela>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB58 MPI | `sifli,sf32lb58-mpi` | `CONFIG_XCCELA_SF32LB58_MPI` |
