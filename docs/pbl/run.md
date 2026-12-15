# `pbl run`

Run the firmware with the board's {ref}`runner <pbl-runners>`: in the
emulator for a QEMU board, as a host program or in a browser for a native
board, or flashed to a watch.

```shell
pbl run
```

Arguments after `--` go to the program the runner starts, e.g. QEMU:

```shell
pbl run -- -d guest_errors
```

## In the emulator

On a QEMU board, the `qemu` runner launches the firmware in the emulator:

```shell
pbl configure --board qemu_pebble/m33 pebble/apps/normal
pbl build
pbl run
```

The flash image is rebuilt on every launch; `--keep-flash-image` keeps it,
and with it installed apps, data and Bluetooth bondings.

The launched QEMU exposes:

- An interactive QEMU monitor on the launching terminal (`-monitor stdio`)
- A programmatic socket monitor (`-monitor unix:build/qemu-mon.sock`)
- The serial console over TCP on `localhost:12345`, for {doc}`console`, and
  for the Pebble protocol sessions of {doc}`emulator` and the `pebble` tool
- The serial protocol that drives the emulated hardware over TCP on
  `localhost:12344`, for {doc}`emulator` and the `pebble` tool

UART1 output is also captured to `uart1.log` in the repository root.
{doc}`../development/emulation/emulator` covers what the emulator models and how to
operate it.

## On the host

On the native board, the `native` runner starts the
{doc}`native simulator <../development/emulation/native_simulator>`, with
its external flash in `pebbleos-flash.bin` in the build directory, kept
across runs, and the same two TCP ports as the emulator: the console on
`localhost:12345`, which the terminal keeps as well, and the serial protocol
that drives the simulated hardware on `localhost:12344`. Arguments after `--`
are the program's own options, e.g. a window scale factor:

```shell
pbl configure --board native pebble/apps/normal
pbl build
pbl run -- -s 2
```

`--bt-hci` connects the Bluetooth HCI UART of a `CONFIG_NIMBLE_HCI_DRIVER` build
to a controller, and `--bt-addr` gives the watch its Bluetooth address, as in
the emulator.

## In a browser

The `wasm` variant of the native board is run by the `wasm` runner: it serves
the build directory on `localhost`, port 8000 or `--http-port`, and opens
the page in a browser, unless `--no-browser` is given. `Ctrl-C` stops it;
reloading the page picks up a rebuild.

```shell
pbl configure --board native/wasm pebble/apps/normal
pbl build
pbl run
```

## On a watch

On a watch, running the firmware is flashing it. With a
{doc}`programmer <../programmers/index>` connected as the
{doc}`board's page <../boards/index>` shows, the board's runner writes it
directly. The `sftool` runner talks to the watch over a serial port, given
with `--tty`, e.g. `/dev/ttyACM0` or `/dev/tty.usbmodem1102`:

```shell
pbl run --tty /dev/ttyACM0
```

With the device in a {doc}`lab file <lab>`, its ports need not be given.

The first time, the system resources have to be written too. The `sftool`
runner, and the `openocd` and `nrfutil` ones on asterix, take `--resources`;
otherwise, image them over the serial console once the firmware is running,
with {doc}`image_resources`.

`pbl run` flashes every image of the build, such as the bootloader the
firmware boots with (see {ref}`application-images`). `--image app` flashes
only the application.

A recovery firmware build is flashed to run, like any other. `--provision`
installs it instead the way a watch is provisioned, where the bootloader
takes it from: on asterix, whose bootloader copies the firmware into place,
it is written to its partition of the external flash and the firmware is
erased from the internal flash, so the bootloader copies the recovery
firmware in on the next boot. On the SF32LB watches the recovery firmware
runs from its partition, so it is flashed there either way.

When both firmware and resources are written, the watch boots into the
main application; {doc}`console` shows its logs.

A watch without a programmer is flashed through its phone with the `phone`
runner, which reaches the Pebble app's
[Developer Connection](https://developer.repebble.com/guides/tools-and-resources/developer-connection/)
in one of three ways, picked with `--via`.

An Android phone connected over
[adb](https://developer.android.com/tools/adb), the default, needs nothing
else: the runner starts the Developer Connection itself and reaches it
through an adb port forward. Pass `--adb-serial` when adb sees more than one
phone:

```shell
pbl run -r phone
```

Any phone is reached through the cloud when signed in to the same account
as `pebble login`, from the [`pebble` tool](https://developer.repebble.com/sdk/)
installed separately:

```shell
pbl run -r phone --via cloud
```

A phone on the same network is reached directly: enable the Developer
Connection in the Pebble app and pass the address it shows, which implies
`--via ip`:

```shell
pbl run -r phone --address $IP
```

The runner packages the build into a {doc}`bundle`, firmware and system
resources together, so `--resources` is implied, and sends it to the app in
one message. The app installs it over Bluetooth as it does any firmware
update, rebooting the watch into PRF first when needed, e.g. when the
bundle is for the slot the watch runs from, and reports its progress. The
runner reconnects when the watch reboots and the connection drops.

On boards with two firmware slots, the watch writes the slot it does not
run from, while PRF always writes slot 0: a slot 0 build, the default,
always installs, while a slot 1 build only installs on a watch running from
slot 0.

Older app versions cannot install bundles, and the runner stops with an
error asking to update the app.

## Options

```{pbl-command} run
```
