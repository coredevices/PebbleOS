# EtherCAT slave controller: Events

This sample gives the board's EtherCAT slave controller its SII, an identity
named `PebbleOS ESC` with a mailbox and 32 bits of process data each way, and
logs what the master makes it do: the state it requests, which the controller
takes over by device emulation, the SyncManagers it activates, what it writes
into the mailbox, the outputs it sends, which come back as the inputs, and the
SYNC0 pulses of the distributed clocks.

On a native build, the controller is on the host interface given with `-E`, as
one end of a veth pair whose other end an EtherCAT master drives (see
{doc}`../../drivers/esc`).

```{pebbleos-sample}
:path: samples/drivers/esc
:sources: src/main.c
:output:
```
