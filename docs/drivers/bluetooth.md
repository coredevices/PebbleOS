# Bluetooth HCI

A Bluetooth controller a host talks HCI to, as H4 packets: a packet type byte,
then the packet. Opening it powers it up and sets it up, which can take
seconds, as for a controller loaded with a patch or a processor that
calibrates its radio as it boots. It then hands what it receives to a
callback, from an interrupt or a thread, one call at a time.

The callback says how much it took. What it did not take waits, in the driver
or in the controller, until the host calls `pbl_bt_hci_rx_resume()`, where the
transport lets it: behind shared memory or a UART that holds bytes back, the
controller waits for the host; a driver that cannot stop its controller drops
what is not taken.

A packet is sent between `pbl_bt_hci_tx_begin()`, which is given its length,
and `pbl_bt_hci_tx_end()`, so the driver can wake the controller first, write
nothing until all of it fits, or buffer it whole for a controller with an API
of its own. Other threads wait until it ends.

Drivers select `CONFIG_BT_HCI_BREDR` when they may drive a dual-mode
controller and `CONFIG_BT_HCI_SCO` when they carry synchronous data, which the
host follows.

Users include `include/pbl/drivers/bt_hci.h`, where the controller is opaque.
Drivers include `include/pbl/drivers/bt_hci/driver.h`, which adds the
controller structure, its operations and `pbl_bt_hci_rx()`.

| | |
| --- | --- |
| Directory | `drivers/bluetooth` |
| Headers | `pbl/drivers/bt_hci.h`, `pbl/drivers/bt_hci/driver.h` |
| Kconfig | `CONFIG_BT_HCI`, selected by `CONFIG_NIMBLE_HCI_DRIVER` |
| Role | `bt_hci` |
| API | {apidoc}`API reference <drivers_bt_hci>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ST BlueNRG-MS | `st,bluenrg-ms` | `CONFIG_BT_HCI_BLUENRG` |
| Nordic SoftDevice Controller | `nordic,nrf54l15-radio` | `CONFIG_BT_HCI_NRF_SDC` |
| SiFli SF32LB LCPU | `sifli,sf32lb52-lcpu`, `sifli,sf32lb57-lcpu` | `CONFIG_BT_HCI_SF32LB` |
| TI CC256x | `ti,cc2560` | `CONFIG_BT_HCI_TI_CC256X` |
| H4 over UART | the board's `bt_hci_uart` UART | `CONFIG_BT_HCI_UART` |

The SoftDevice Controller runs in the image, from the nonfree libraries, on the
multiprotocol service layer. It has a C API rather than HCI framing: the
driver runs each command and queues its answer, and takes the events and data
of the controller on a thread of its own. It is a low energy controller only.

The SiFli SF32LB driver binds to the LCPU node next to its remote processor
driver, and boots the LCPU when opened, with the identity address of the
eFUSE in the controller's configuration. H4 packets go through a byte ring
each way in shared memory, and received data is handed over from the doorbell
interrupts. On the SF32LB52, the audio of synchronous connections comes and
goes in rings of its own, which the driver turns into H4 synchronous data,
between two packets.

The TI CC256x driver loads the init script at power-up, then lets the
controller sleep with HCILL. The H4 over UART driver is for controllers that
need no setup: it pauses reception while the host has no room.
