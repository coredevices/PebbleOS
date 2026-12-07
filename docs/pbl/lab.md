# `pbl lab`

Show the lab: the devices, power supplies and Bluetooth dongles wired to
this host, whether their ports are there, which session holds them, and
the device the build runs on.

```shell
pbl lab
pbl lab --json
```

```text
lab: /home/me/.config/pbl/lab.yaml
build: build (obelix@pvt), on device obelix
devices:
 * obelix: obelix@pvt
      serial: /dev/tty.wchusbserial5B7A1355001, in use by pid 4242 (pbl console, since 2026-11-02T10:12:03+01:00, in /home/me/pebbleos)
   getafix: getafix@dvt2
      serial: /dev/tty.wchusbserial5B7A1354971 (missing)
      supply: ppk2 at 3800 mV
supplies:
   ppk2: ppk2, auto
```

`--json` prints the same for scripts and agents: per port, `present`
(`false` when the device node is not there, `null` when it cannot tell),
`usb`, the USB selector the lab gives it as, if any, and `locked_by`, the
session holding it, and per device its `voltage_mv`.

(pbl-lab-file)=

## Lab files

A lab file (YAML) describes the hardware wired to this host, and nothing
else. `pbl` reads it from `--lab`, else `$PBL_LAB`, else
`~/.config/pbl/lab.yaml`.
`tools/libs/pbl-cli/lab.example.yaml` describes the format:

```{literalinclude} ../../tools/libs/pbl-cli/lab.example.yaml
:language: yaml
:lines: 4-
```

A serial port, a device's `serial` or a supply's or a dongle's `port`, is
either a device path or the USB device providing it,
`usb:VID:PID[:SERIAL][#N]`, with the IDs in hexadecimal. Device paths can
change when a device is plugged into another USB port, as macOS names some
devices after where they sit on the bus; the USB device's serial number
does not. `pbl` looks the device up when it reads the lab file and uses the
device path it has now, which `pbl lab` shows with the selector it came
from:

```yaml
devices:
  asterix:
    board: asterix
    serial: usb:2e8a:000c:E663709787823A2E
supplies:
  ppk2-asterix:
    type: ppk2
    port: usb:1915:c00a:F6B93626FD88#0
```

The serial number can be left out when only one device has those IDs. A
device with several serial ports needs `#N`, its port from 0 in USB
interface order; ports the OS shows twice, through two drivers, count once.
A lab file whose selector matches several devices or ports does not load,
and says which ones it matches; one whose device is not plugged in loads,
and `pbl lab` shows the port as missing. On Linux, the paths under
`/dev/serial/by-id/` are another way to name a port by its device.

A device's `voltage` is the voltage its supply gives it, in millivolts:
its battery's when the supply replaces a battery, its rail's for a board
that a supply powers in place of its regulator. A device with a supply
must give one: nothing guesses a voltage, and a lab file without it does
not load. It belongs to the device rather than the supply, so that moving
a supply to another device cannot carry over a voltage wrong for it.
{doc}`power` starts the supply at it and {doc}`itest` tests at it; both
take `--voltage` instead.

Commands that reach a device take the ports the command line leaves out
from the lab's device for the build: {doc}`run`, {doc}`erase`,
{doc}`debug` and {doc}`debugserver` (`--tty`, `--probe`), {doc}`console`
(`--tty`), {doc}`image_resources` and {doc}`image_recovery`
(`--tty`), and {doc}`itest`, which takes its whole setup from it. The device
is the one given with `--device`, else the one on the port given with
`--tty`, else the one running the build's board; when several do, `--device`
has to pick one. {doc}`power` powers it with its supply. With a lab in
place, a device is a `pbl run` away:

```shell
pbl run --resources
pbl console
```

The USB integration tests find the board's own USB device by its vendor
and product IDs, and for the USB test function by its interface. Boards
running the same USB sample share them, so a device's `usb` entry says
where its device sits on the host's bus: the bus number, then the hub
ports down to it, as pyusb gives them (`bus`, `port_numbers`), e.g.
`1-1.3.4`; on Linux, the name of the device under `/sys/bus/usb/devices`,
whose tree `lsusb -t` shows. Without it, the tests take
the only matching device and fail when there are several.

(pbl-lab-locks)=

## Locks

While a command uses a port, it holds a lock on it, so that sessions
running in parallel, people or agents, do not use the same device at once.
Another command that needs the port fails right away, naming who holds it:

```text
error: serial port /dev/tty.wchusbserial5B7A1355001 is in use by pid 4242 (pbl console, since 2026-11-02T10:12:03+01:00, in /home/me/pebbleos)
```

With `--wait`, it waits for the port instead, saying who it waits for, until
it is free or the command is canceled. With `--wait SECONDS`, it waits that
long for each port, and fails the same way if the port stays in use. Nested
commands, such as the flash of an {doc}`itest` session, inherit it.

```shell
pbl run --wait
pbl run --wait 1800
```

A session keeps a device across its commands by keeping its supply on (see
{doc}`power`), while the serial port is free between them. So `--wait` also
waits while another checkout holds the device's supply; the supply your own
checkout holds does not count, as sessions are told apart by their
checkouts. Use one checkout per session.

Serial ports are locked by their device path, whether given with `--tty` or
taken from the lab, so a `pbl console` on the debug UART blocks the `sftool`
runner, which needs the same port, but not an `openocd` flash over the
probe. Debug probes are locked per lab device. An {doc}`itest` session on a
device holds all of its ports, its supply (unless a {doc}`power` session
holds it, which it then uses) and its dongles for as long as it runs; the
commands it runs itself go through, and do not wait for the supply.

The locks are `flock`s on files in `$PBL_LOCK_DIR` (default: a `pbl-<uid>`
directory in the system's temporary directory). The kernel drops them when
their process exits, so a crashed session leaves none behind.

## Options

```{pbl-command} lab
```
