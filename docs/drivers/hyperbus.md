# HyperBus

A HyperBus controller drives one HyperBus memory and maps it. The driver of
the memory reaches its registers and sets the bus up through this class,
without knowing the controller.

Memory drivers include `include/pbl/drivers/hyperbus.h`, which holds the
controller and the calls on it. Controller drivers include
`include/pbl/drivers/hyperbus/driver.h`, which adds the controller operations
and its initializer macro.

| | |
| --- | --- |
| Directory | `drivers/hyperbus` |
| Headers | `pbl/drivers/hyperbus.h`, `pbl/drivers/hyperbus/driver.h` |
| Kconfig | `CONFIG_HYPERBUS`, selected by the drivers and code that use it |
| API | {apidoc}`API reference <drivers_hyperbus>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| SiFli SF32LB MPI | `sifli,sf32lb57-mpi`, `sifli,sf32lb52-mpi` | `CONFIG_HYPERBUS_SF32LB_MPI` |
