# Console

The console is one serial port, the board's `CONSOLE_UART`, at
`CONFIG_CONSOLE_BAUDRATE`. It is plain text, so any terminal works: log lines
print above the shell's prompt, and the shell is always listening. Its code is
in `subsys/console/`, and `tools/libs/pbl-console` is the host side.

Release firmware has no console (`CONFIG_CONSOLE`), unless it is manufacturing
firmware: no shell, no serial logs, and nothing listening on the port.

Use `pbl console` to get log lines dehashed on builds that hash them; it is
otherwise a plain terminal.

The console is set up during boot, before the device model, and is where the
kernel's `pbl_print()` writes, such as the boot banner: see
{doc}`../kernel/print`.

Once the port is ready, output is queued in its transmit buffer, which the
port's interrupt sends (see {doc}`../drivers/uart`): a log line costs a copy,
and the writer waits only when the buffer is full. A restart or power-off sends
what is queued first, and `pbl_console_panic()`, called on fatal errors, sends
it and keeps the console polled from then on.

With `CONFIG_CONSOLE_STDOUT`, the C library's standard output and error go to
the console too, so `printf()` prints there, under the console lock. Picolibc
writes one character at a time, so a log line can land in the middle of a
printed one; interrupts must not print. With newlib, stdio is made thread safe
with kernel mutexes, and the full newlib's `printf()` takes about 2.5 KB of
stack. Native builds print to the process's standard output and error,
unbuffered, as their console goes there.

## Frames

Binary data travels in frames between the text lines:

```
ESC _ <channel> <base64(seq, payload, crc32)> ESC \
```

The channel is one character. The CRC-32 is `pbl_crc32()` of the channel, the
sequence number and the payload, little-endian. A payload is at most
`PBL_CONSOLE_FRAME_MTU` (512) bytes. The firmware only sends frames once a host has
started using them, so a terminal does not see them. Anything received that
does not look like a frame goes back to being text, which keeps a stray escape
sequence from wedging the console.

| Channel | Use |
|---|---|
| `A` | Acknowledgment, of the sequence number in its payload |
| `P` | The Pebble protocol |
| `B` | Flash imaging |
| `C` | CAN frames of the console CAN controller |

Other channels have a receiver, defined with `PBL_CONSOLE_CHANNEL_DEFINE()`,
whose function gets the payload of each new frame on the channel, and
optionally every acknowledgment from the host.

The host sends one frame at a time, and repeats it after a second without
acknowledgment. The firmware handles a frame on SysWorkq and acknowledges it
afterwards, so the acknowledgment says that it was handled, and whatever the
firmware sent in response comes before it. A repeated sequence number is
acknowledged without handling the frame again, except 0, for frames that do no
harm if handled twice.

The firmware sends with sequence number 0 and does not wait for the host. A
damaged frame from the firmware leaves a hole in the stream, so the host ends
the session and opens another. Log messages from interrupts wait in a ring
buffer until the main task can write them, to stay out of the middle of a frame.

## Pebble protocol

The payload starts with an opcode: 1 for data, which is the protocol's byte
stream, 2 to open a session and 3 to close it. The firmware answers open and
close with the same opcode, and data without a session with close, as after a
restart.

## Flash imaging

This channel lets the host write regions of flash (`CONFIG_CONSOLE_IMAGING`).
The application defines the regions with `PBL_CONSOLE_IMAGING_REGION_DEFINE()`
(`pbl/console/imaging.h`), each with an ID, a function returning its extents and
an optional one run once it is written. The payload starts with an opcode, and
integers are little-endian:

| Opcode | Arguments | Response |
|---|---|---|
| 1, erase | address, length (u32) | 128 when erased |
| 2, write | address (u32), data | none; the acknowledgment says it is written |
| 3, CRC-32 | address, length (u32) | 130, CRC-32 (u32) |
| 4, query a region | region (u8) | 131, address, length (u32) |
| 5, finalize a region | region (u8) | 132 |

Querying or finalizing a region that is not defined responds with 193, as does
any command that fails.

## Reading from the watch

There is no bulk transfer channel. The Pebble protocol's GetBytes endpoint
serves the newest coredump on any build, and files and flash ranges on
non-release builds, which also reaches the other coredump slots. On the host,
`libpebble2.services.getbytes.GetBytesService` works over this channel as it
does over Bluetooth. Reading RAM takes a debugger.
