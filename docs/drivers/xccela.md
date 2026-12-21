# Xccela

An Xccela controller drives one memory on an Xccela bus, an octal DDR bus with
a strobe, and maps it. The driver of the memory reaches its mode registers and
sets the bus up through this class, without knowing the controller.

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
| SiFli SF32LB MPI | `sifli,sf32lb52-mpi` | `CONFIG_XCCELA_SF32LB_MPI` |
