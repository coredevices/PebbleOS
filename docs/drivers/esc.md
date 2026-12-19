# EtherCAT slave controller

An EtherCAT slave controller (ESC) sits on the EtherCAT ports of a device and
processes the frames that pass through it: it answers the master's reads and
writes of its registers, moves the process data through its FMMUs and
SyncManagers, and runs the distributed clocks. The processor reaches the ESC
memory, registers from `0x0000` and process data RAM from `0x1000`, through
the controller's process data interface (PDI). The EtherCAT stack drives the
state machine, the mailbox and the process data there.

The class reads and writes the ESC memory, locking the controller, and hands
the controller's interrupts to a callback: the PDI interrupt, raised by the
events the AL event mask register (`0x0204`) selects, and the SYNC0 and SYNC1
pulses of the distributed clocks, on controllers that bring them out
separately. Values in the ESC memory are little-endian; the register
addresses and bits are in `pbl/drivers/esc.h`.

A controller reads its configuration, the SII, from an EEPROM the master can
write. On controllers whose EEPROM the PDI emulates, the application gives the
content with `pbl_esc_set_sii()`.

Users include `include/pbl/drivers/esc.h`, where the controller is opaque.
Controller drivers include `include/pbl/drivers/esc/driver.h`, which adds the
controller structure, its operations and `pbl_esc_report_events()`.

| | |
| --- | --- |
| Directory | `drivers/esc` |
| Headers | `pbl/drivers/esc.h`, `pbl/drivers/esc/driver.h` |
| Kconfig | `CONFIG_ESC`, selected by the EtherCAT stack |
| API | {apidoc}`API reference <drivers_esc>` |
