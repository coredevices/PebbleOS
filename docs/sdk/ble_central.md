# Bluetooth LE accessories

From SDK revision 122 (version 5.121), apps and workers can connect to
Bluetooth Low Energy accessories themselves, without the phone, through the
`ble_central_*()` API of `pebble.h`: heart rate straps, cycling and running
sensors, thermometers, and anything else that offers GATT services.

`ble_central_is_supported()` tells whether the watch can. On a watch that
cannot, every function says so with `BLECentralResultErrorNotSupported`.

## Permission

The user decides, in the phone app, whether an app may use Bluetooth
accessories. Declare it in `package.json`, with `manifestVersion` 2, and say
why:

```json
"usesPermissions": [
  { "name": "Bluetooth", "reason": "To show the heart rate of your strap" }
]
```

The phone app asks when the app is installed and sends the answer to the
watch. Without it, `ble_central_set_handlers()`, `ble_central_scan_start()`
and `ble_central_connect()` return `BLECentralResultErrorPermissionDenied`,
as they do with a phone app that does not know the permission. If the user
withdraws it later, the scan stops and every connection drops, as
`scan_stopped` and `disconnected` tell, and nothing new may start. The
firmware's own apps need no permission. The build fails for an app that uses
the API without declaring it.

## Use

Everything is asynchronous. An app sets its handlers first, then asks: each
request that returns `BLECentralResultOk` is answered exactly once, by a
handler, even when the accessory goes away.

1. `ble_central_set_handlers()` starts using the API, with the handlers to
   call.
2. `ble_central_scan_start()` looks for accessories that advertise one of
   the given services, or a name. `ble_ad_find()` reads what an
   advertisement holds.
3. `ble_central_connect()` connects to one, and gives the connection.
4. `ble_central_discover()` finds a service and its characteristics, in the
   order asked for.
5. `ble_central_read()`, `ble_central_write()`,
   `ble_central_write_without_response()` and `ble_central_subscribe()` use
   them. A subscribed characteristic's values come to the `notified`
   handler.
6. `ble_central_release()` drops everything; it is also done when the app
   exits.

`BLE_SIG_UUID()` makes the UUID of a standard service or characteristic
from its 16 bits:

```c
static const Uuid s_hr_service = BLE_SIG_UUID(0x180D);
static const Uuid s_hr_measurement = BLE_SIG_UUID(0x2A37);

static void prv_scan_report(const BLEScanReport *report, void *context) {
  ble_central_scan_stop();
  ble_central_connect(&report->address, 0, BLECentralPriorityLowPower, &s_conn);
}

static void prv_connected(BLEConnection conn, BLECentralResult result, void *context) {
  if (result == BLECentralResultOk) {
    ble_central_discover(conn, &s_hr_service, &s_hr_measurement, 1);
  }
}

static void prv_discovered(BLEConnection conn, BLECentralResult result,
                           const BLECharacteristic *chrs, uint8_t num, void *context) {
  if (result == BLECentralResultOk && chrs[0].value_handle != 0) {
    ble_central_subscribe(conn, &chrs[0], true);
  }
}

static void prv_notified(BLEConnection conn, uint16_t handle, const uint8_t *data,
                         uint16_t length, void *context) {
  const uint16_t bpm = (data[0] & 1) ? (data[1] | (data[2] << 8)) : data[1];
  ...
}

ble_central_set_handlers((BLECentralHandlers){
  .scan_report = prv_scan_report,
  .connected = prv_connected,
  .discovered = prv_discovered,
  .notified = prv_notified,
}, NULL);
ble_central_scan_start(&(BLEScanFilter){
  .service_uuids = &s_hr_service,
  .num_service_uuids = 1,
});
```

The firmware's `BLE Heart Rate` demo app
(`pebble/apps/normal/demo/ble_hrm_demo/`, `DEMO_APP_BLE_HRM_DEMO`) is the
whole of it.

## Limits

- The watch neither pairs nor bonds with accessories. What needs an
  encrypted link is out of reach; a protocol that has its own security, as
  vehicle keys have, runs over plain characteristics.
- One app or worker scans at a time, and a scan stops by itself after at
  most a minute. Scanning and connecting cost power; scan only as long as
  needed, and prefer `BLECentralPriorityLowPower` for slow sensors.
- The watch connects to one accessory at a time, and to a few at once. A
  connection is dropped when its app exits: an app that must stay connected
  in the background does it in its worker.
- A value read or notified carries at most 256 bytes, and at most what fits
  in one packet. A write carries at most 512 bytes; one without response at
  most the MTU less 3 bytes (`ble_central_get_mtu()`).
- The answers to an app's requests are never dropped, but notifications and
  advertisements that come faster than the app takes them are. A request
  made while too many answers are pending is refused with
  `BLECentralResultErrorBusy`.
- An error the accessory answered with is `BLECentralResultAttErrorBase`
  plus its ATT error code.
