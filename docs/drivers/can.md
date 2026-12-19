# CAN

A CAN controller sends and receives CAN and CAN FD frames. It is configured
and given its acceptance filters while stopped, then joins the bus; received
frames are handed to a callback from its interrupt, and frames are sent
waiting for their transmission or with a callback for its outcome. The class
computes the bit timing from the bit rates and sample points.

A controller that goes bus off leaves the bus, completing the frame in flight
with `-ENETDOWN`, and rejoins it after the recovery sequence ISO 11898-1
specifies: 128 occurrences of 11 recessive bits. With
`PBL_CAN_MODE_MANUAL_RECOVERY`, it stays bus off until `pbl_can_recover()`,
then rejoins once it has seen that sequence.

With `PBL_CAN_MODE_ONE_SHOT`, a frame is sent once: if it meets an error or
loses arbitration, it completes with `-EIO` instead of being sent again.

The controller counts the errors it sees, by kind (bit, stuff, form,
acknowledgment, CRC), the arbitrations it lost, the frames it dropped for lack
of room and the times it went bus off; `pbl_can_get_stats()` returns them.

Users include `include/pbl/drivers/can.h`, where the controller is opaque.
Controller drivers include `include/pbl/drivers/can/driver.h`, which adds the
controller structure, its operations and the calls only drivers make, as
`pbl_can_receive()` and `pbl_can_tx_done()`.

| | |
| --- | --- |
| Directory | `drivers/can` |
| Headers | `pbl/drivers/can.h`, `pbl/drivers/can/driver.h` |
| Kconfig | `CONFIG_CAN`, enabled by the application, or `CONFIG_CAN_BUS` for the board's bus |
| API | {apidoc}`API reference <drivers_can>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Fraunhofer IPMS CAN-CTRL | `sifli,sf32lb57-can` | `CONFIG_CAN_IPMS_CANFD` |
| SocketCAN, on native builds |  | `CONFIG_CAN_SOCKETCAN` |
| Console |  | `CONFIG_CAN_CONSOLE` |
| Qorvo PAC55XX CAN | `qorvo,pac55723-can` | `CONFIG_CAN_PAC55XX` |
| STM32 bxCAN | `gd,gd32e507-can` | `CONFIG_CAN_STM32_BXCAN` |
| Bosch M_CAN (STM32L5 FDCAN) | `st,stm32l5-fdcan` | `CONFIG_CAN_M_CAN` |

The IPMS CAN-CTRL controllers of the SF32LB57 support neither loopback nor CAN
FD.

A native build joins the host's CAN interface given with its `-n` option, as
`vcan0`, through SocketCAN, on Linux. The bit rates are the interface's.

The console controller carries CAN frames on the console's `C` frame channel
(see {doc}`../subsystems/console`), so a host reaches a CAN stack, as CANopen,
over the console of a device without a CAN bus. An application uses it as
`CONSOLE_CAN` (`pbl/drivers/can/console.h`), or makes it the `can_bus` role in
its `roles.yml`.

The PAC55XX controller supports neither loopback nor CAN FD, and sends one
frame at a time. Its hardware filter cannot tell standard identifiers from
extended ones, so it takes every frame and the driver applies the filters.

The bxCAN driver serves the controllers with the registers of the bxCAN of
the STM32, as CAN0 and CAN2 of the GD32E507, for classic CAN. It holds three
frames to send, which go out in the order they were queued, and gives each
filter a bank of the hardware. Once error passive it stops reporting bus
errors. The controller does not tell when its error counters fall, so while
it is not error active the driver reads the state of the bus again when a
frame goes through and every 100 ms, which is how long the end of a bus off
or of an error passive state may take to be reported on a quiet bus.

The M_CAN controller of the STM32L5 sends up to three frames at a time, from its
transmit FIFO, and takes eight filters, standard or extended. Its loopback is
internal: the frames sent are received, and the bus only sees recessive bits.

## Shell

With `CONFIG_CAN_SHELL`, the `can` command configures and starts a
controller, sends frames, in the `cansend` syntax, and shows the frames it
receives:

```text
can config can1 500000
can start can1
can send can1 123#DEADBEEF
can send can1 12345678##1000102030405060708090a0b
can dump can1 10
can stats can1
```

A data bit rate after the nominal one enables CAN FD, as in
`can config can1 500000 2000000`. Modes follow the bit rates, as in
`can config can1 500000 one-shot manual-recovery`; `can recover can1` then
starts the recovery from bus off.
