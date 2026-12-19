# EtherCAT

`subsys/ethercat/` runs an EtherCAT device on an
{doc}`EtherCAT slave controller <../drivers/esc>` (ESC): the EtherCAT state
machine (ESM) the master drives, the mailbox, and the process data exchange.
The controller handles the frames on the wire; the stack reaches its memory
through the process data interface (PDI) and acts on its interrupts. Mailbox
protocols register a handler for their messages.

| | |
| --- | --- |
| Directory | `subsys/ethercat` |
| Headers | `pbl/ethercat/ethercat.h` |
| Kconfig | `CONFIG_ETHERCAT`, enabled by the application |
| API | {apidoc}`API reference <subsys_ethercat>` |

## Overview

A device is one controller, laid out as its SII describes it: the receive and
send mailboxes on SyncManagers 0 and 1, the outputs and inputs on
SyncManagers 2 and 3. `struct pbl_ethercat_device` gives that layout, with the
SII content for controllers whose EEPROM the PDI emulates. The controller's
interrupt only wakes the device's thread, `EtherCAT`, which reads the AL event
request register and handles every event pending, until none is left, then
calls the application back with no lock held.

## State machine

The master requests states in the AL control register; the device answers in
the AL status register, with an AL status code when it refuses one.

| Change | Checks | Refused with |
| --- | --- | --- |
| Init to PreOp | SyncManagers 0 and 1: start, size, mailbox mode, direction, enabled | 0x0016 |
| PreOp to SafeOp | the state callback, which sets the process data sizes; SyncManagers 2 and 3 against them; the SYNC0 cycle, if the master activates it | the callback's code, 0x001D, 0x001E, 0x0036 |
| SafeOp to Op | the state callback | the callback's code |
| Down | none: any lower state at once | |
| Init to Boot | | 0x0013 |
| Any other | | 0x0011, 0x0012 for an unknown state |

States go up one step at a time. A refused change leaves the error indication
set, and the device ignores requests until the master acknowledges it with the
error acknowledge bit of the AL control register. The application reports its
own errors with `pbl_ethercat_error()`: the device drops from Op to SafeOp and
shows the error.

## Mailbox

Messages the master writes are handed to the handler of their type, past the
mailbox header; a message with the counter of the previous one is a repeat
and is dropped, one of a type without a handler gets a mailbox error reply.
`pbl_ethercat_mbx_send()` queues messages for the master, up to
`CONFIG_ETHERCAT_MBX_QUEUE`, written one at a time as the master reads them.
When the master toggles the repeat request of SyncManager 1, the last message
is written again.

## Process data

In SafeOp and Op, each cycle reads the outputs and hands them to the
`outputs` callback in Op only, then asks the `inputs` callback for the inputs
and writes them. The inputs are written once on entering SafeOp, so the master
reads valid ones from its first frame. Cycles run on:

- the distributed clocks SYNC0 signal, when the master activates it;
- otherwise the outputs written by the master;
- otherwise, for devices with inputs only, the inputs read by the master.

When the master enables the watchdog of the outputs SyncManager, the device
checks the controller's watchdog status every `CONFIG_ETHERCAT_WD_POLL_MS` in
Op, and drops to SafeOp with 0x001B when it expires.
