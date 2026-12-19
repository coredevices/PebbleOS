# EtherCAT slave controller

An EtherCAT slave controller (ESC) sits on the EtherCAT ports of a device and
processes the frames that pass through it: it answers the master's reads and
writes of its registers, moves the process data through its FMMUs and
SyncManagers, and runs the distributed clocks. The processor reaches the ESC
memory, registers from `0x0000` and process data RAM from `0x1000`, through
the controller's process data interface (PDI). The EtherCAT stack drives the
state machine, the mailbox and the process data there (see
{doc}`../subsystems/ethercat`).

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

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Microchip LAN9252, on SPI | `microchip,lan9252` | `CONFIG_ESC_LAN9252` |
| POSIX, on native builds |  | `CONFIG_ESC_POSIX` |

The LAN9252 driver reaches the registers below `0x1000` in aligned accesses
of 1, 2 or 4 bytes, through the controller's indirect register interface, and
its 4 KiB of process data RAM through its FIFOs, any length and alignment in
one command. The IRQ output stays asserted while an AL event of the mask is
pending, so it takes an edge interrupt, and the stack clears every pending
event before it waits for the next one. SYNC0 and SYNC1 reach it through the
AL event mask, as PDI interrupts. The controller reads its SII from a real
EEPROM.

A native build is the last slave of the EtherCAT segment on the host network
interface given with its `-E` option, on Linux: a master on the other end of a
veth pair finds it, with no hardware. A thread of the build takes the EtherCAT
frames of the interface, processes their datagrams against the ESC memory and
sends them back, the source MAC address made locally administered, as a
controller whose port 0 is the only one open does. The controller has 8 FMMUs,
bit-oriented, 8 SyncManagers, in mailbox and 3-buffer modes, 8 KB of process
data RAM, 64-bit distributed clocks, the system time from the host's monotonic
clock, and the SII given with `pbl_esc_set_sii()`, whose writes by the master
only change its copy. SYNC0 pulses follow the host's timers: at cycles of a
millisecond or more, and the pulses the host is too late for are skipped. The
watchdogs never expire. Without an interface, the controller is not ready.

```shell
ip link add ecat0 type veth peer name ecat1
ip link set ecat0 up
ip link set ecat1 up
./build/pebbleos -E ecat1
```

The build needs to open raw sockets, as root or with `CAP_NET_RAW`; the master
then runs on `ecat0`.
