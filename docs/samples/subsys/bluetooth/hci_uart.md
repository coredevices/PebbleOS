# Bluetooth: HCI over UART

This sample makes the board a Bluetooth controller for another host: it
opens the board's controller, the `bt_hci` role, with no host stack of its
own, and carries H4 packets between it and the UART of the
`bt_hci_host_uart` role.

What the controller sends goes to the UART as it comes. What the host sends
is cut into packets by their headers, and each goes to the controller whole,
as `pbl_bt_hci_tx_begin()` needs its length. A byte that starts no packet is
dropped, so that the stream can find its way back to the next one.

On the nRF54L development kits, the UART is the interface MCU's virtual COM
port 1, at 1 Mbaud and without flow control, and the console stays on port 0.
The sample turns the FLPR core off, as it would print on port 1, and links
the multirole SoftDevice Controller, so that the host can also scan and
connect. On Linux, attach the port to the kernel's Bluetooth stack:

```shell
sudo btattach -B /dev/ttyACM1 -S 1000000 -N
```

`-N` keeps the line without flow control. The controller then shows in
`bluetoothctl`, or serves other hosts, as Bumble's.

```{pebbleos-sample}
:path: samples/subsys/bluetooth/hci_uart
:sources: src/main.c
:output:
```
