# Central

`pbl/bluetooth/central.h` (`BT_CENTRAL`) lets the device connect to
Bluetooth Low Energy accessories itself: heart rate straps, cycling and
running sensors, thermometers, vehicle keys. Until it, the device was only
ever a peripheral, which the phone connects to. Its clients scan for
accessories, connect to them, find their services and characteristics, and
read, write and subscribe to them.

| | |
| --- | --- |
| Directory | `subsys/bluetooth/central` |
| Header | `pbl/bluetooth/central.h` |
| Kconfig | `CONFIG_BT_CENTRAL` |
| API | {apidoc}`API reference <bluetooth_central>` |

It is off by default, as it costs memory and is yet to be proven on every
watch: `CONFIG_BT_CENTRAL=y` turns it on, and with it the service for apps
below. `CONFIG_DEMO_APP_BLE_HRM_DEMO=y` adds a demo app that shows the rate of
a heart rate strap:

```sh
pbl configure --board asterix pebble/apps/normal -DCONFIG_BT_CENTRAL=y -DCONFIG_DEMO_APP_BLE_HRM_DEMO=y
```

## The phone and the accessories

An accessory must get nothing of what the phone has. The connections the
device makes are told apart from the phone's by their role: the device is
the master of a connection to an accessory, and the slave of the phone's.
`pbl_bt_gap_is_central()` tells which one a connection is, and the rest of
the stack goes by it:

- Advertising goes on while an accessory is connected, and the phone's link
  (`link.c`) ignores accessories: neither their connections nor their
  parameter updates are the phone's.
- The Pebble Pairing Service will not be triggered by an accessory, and its
  status is not notified to one.
- Reversed PPoGATT refuses an accessory that subscribes, though the link is
  encrypted.
- The store refuses to write a bond for an accessory: the device neither
  pairs with nor bonds to one. A request to pair from one is refused, or runs
  out. What needs an encrypted link, or a bond, is out of reach.

## How it runs

All calls into NimBLE are made on the host task: the functions, which may be
called from any thread, queue the work and post one event to the host's
queue. Events reach the clients on the host task, without the subsystem's
lock held, so that a client may call back into it.

- One client scans at a time. A scan is filtered on up to four service UUIDs
  (of any size, compared as 128 bits) and the start of a name, and the scan
  responses of an accessory that passed are let through. A scan stops after
  its duration, at most `BT_CENTRAL_SCAN_MAX_DURATION_S`.
- The device connects to one accessory at a time, the oldest asked for
  first. The scan pauses while it connects and resumes after, for the time it
  had left. Each connection is told by an id that is never used again.
- After a connection is up, the MTU is exchanged, before what the client
  asked for.
- Each connection runs its GATT operations one at a time, apart from the
  others, so that a slow accessory holds up only its own client. The
  operations a client may queue on a connection are capped
  (`BT_CENTRAL_MAX_QUEUED_OPS`).
- A discovery finds a service by its UUID, then its characteristics, then
  the configuration descriptors of those that notify or indicate.
- A write without response that finds no buffer is tried again, every 20 ms,
  for a second.
- Every operation is answered exactly once. When a connection goes down, its
  operations are answered with `-ENOTCONN` before the client is told the
  connection is down.
- A client that is released stops its scan, and its connections are dropped
  without it being told.

`BT_CENTRAL_MAX_CONNECTIONS` accessories may be connected at once; NimBLE is
given room for them besides the phone.

## Apps and workers

The service in `pebble/apps/common/services/ble_central/`
(`SERVICE_BLE_CENTRAL`) gives the central to apps and workers, as the
`ble_central_*()` API of the SDK ({doc}`../../sdk/ble_central`). Each
process that uses it is a client, and gets a queue of events of its own
(`SERVICE_BLE_CENTRAL_QUEUE_SIZE`), allocated while it uses the API:

- Room is kept in the queue, when a request is made, for its answer, which
  is never dropped. A request that finds the queue full is refused as busy.
- Advertisements, notifications and MTU changes take what room is left, and
  are dropped, and counted, when the process is too slow to take them.
- The process is told through a wire channel when its queue is no longer
  empty, and takes its events with a syscall, in their order. It is told
  again a second later if it has not taken them.
- What a process had is dropped when it exits.

Without the service, the syscalls are still built, and say that the API is
not supported.
