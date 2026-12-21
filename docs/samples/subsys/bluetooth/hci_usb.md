# Bluetooth: HCI over USB

This sample makes the board a USB Bluetooth dongle for a computer: it opens
the board's controller, the `bt_hci` role, with no host stack of its own,
and defines a USB function of the Bluetooth class (`0xe0`, `0x01`, `0x01`)
that carries its packets as the Bluetooth USB transport does:

| Packets | Carried on |
| --- | --- |
| Commands | Class requests on endpoint 0 |
| Events | An interrupt IN endpoint |
| ACL data | A pair of bulk endpoints |

The host sends commands as class requests to the device, with the interface
in `wIndex`, which the stack hands to the function of that interface. An ACL
packet can span several USB packets, and hosts need not end it with a short
one, so the sample reads one USB packet at a time and puts ACL packets back
together by their headers before handing each to the controller. What the
controller sends is cut the same way, events going to the interrupt endpoint
and ACL data to the bulk one, with a zero-length packet after those that
fill their last USB packet, as hosts wait for a short one.

The function has no isochronous interface, so synchronous data is not
carried. The device is a composite one, so the function starts with an
interface association descriptor of the Bluetooth class.

Connect the board's USB device port to a computer. On Linux, `btusb` binds
to the interface, which has to be the device's first, as the sample's is, and the controller then shows in `bluetoothctl` or
`btmgmt info`.

```{pebbleos-sample}
:path: samples/subsys/bluetooth/hci_usb
:sources: src/main.c
:output:
```
