# Integration tests

Integration tests run the firmware as it ships, on the emulator or on a
real watch, and drive it from the outside: pressing buttons, comparing
screenshots, reading logs and measuring current. They are written in
Python with [pytest](https://docs.pytest.org) and live in integration test
roots: `tests/integration`, which has the harness that runs them
(`tests/integration/harness`) and the OS's tests, and
`pebble/tests/integration` for the Pebble application (see
[](#integration-test-roots)). Unit tests, which build parts of the
firmware for the host, are described in [](unit.md).

## Running

`pbl itest` runs the suite against the configured build. On an emulated
board it builds the flash images, boots QEMU headless on a private copy of
them, and shuts it down when the tests are done:

```shell
pbl configure --board qemu_pebble/m33 pebble/apps/normal
pbl build
pbl itest
```

The native board (see [](../emulation/native_simulator.md)) runs as a host process instead, on a
fresh flash file, serving its console and the QEMU serial protocol on TCP
ports. Built with sanitizers, it runs the suite under them:

```shell
pbl configure --board native -DCONFIG_ASAN=y -DCONFIG_UBSAN=y pebble/apps/normal
pbl itest
```

The process's output, sanitizer reports included, is in `native.log` with
the rest of the results.

Anything `pbl itest` does not recognize goes straight to pytest, which it
runs on every root unless tests in one are given, so the usual selection
options work:

- `pebble/tests/integration/bluetooth`,
  `--ignore=pebble/tests/integration/bluetooth`: by area
- `-k settings`: by name
- `pebble/tests/integration/ui/test_navigation.py::test_settings`: a single
  file or test
- `--integration`: what CI runs, see below
- `--collect-only -q`: list the tests without running them
- `-n 4`: run on four emulators or native watches at once, one per
  pytest-xdist worker; most of a test's time is spent waiting on the watch,
  so this scales past the CPU count. Not on a real watch.

Run `pbl itest pebble/tests/integration/system/test_chat.py` on a configured
QEMU watch to exercise {ref}`pp-chat-history`.
The `FakeChat` phone in `pebble_harness.chat` uses the watch's system session.
Tests control when it writes BlobDB rows, replies to Chat requests and sends
images. This lets a test deliver a confirmation before or after a Send result,
or deliver full text after the wearer has moved to another message.

`pbl itest` is only a convenience; the same run is

```shell
PYTHONPATH=tests/integration:pebble/tests/integration \
    pytest -c tests/integration/pytest.ini --rootdir . --build-dir=build \
    tests/integration pebble/tests/integration
```

When calling pytest directly, pass paths as `--option=value`: pytest
reads a bare path argument (a build directory, a tty) as a test path before
it has loaded the harness's options. `pbl itest` loads the harness up front
and has no such limitation.

### On a real watch

Give the debug console's serial port, and optionally have the harness flash
the build first (with `pbl run --resources`, or `--flash-command`):

```shell
pbl -b build-obelix itest --device-serial /dev/tty.usbserial-1 \
    --ppk2 auto --voltage 3800 --flash-before
```

The device type follows the board (`qemu` for emulated boards, `hardware`
otherwise), and can be forced with `--device-type`.

Flash with a PPK2 powering the watch (see [](#current-measurement)): the
harness then repowers the watch and flashes it right away, well within a
second, before the firmware can deep sleep, which leaves its debug UART
reachable only at random.

`--erase-fs` erases the watch's filesystem first (bondings, settings, apps
and data) and the bonding kept for PRF, for a known starting point, with
{doc}`../../pbl/erase` and the board's runner. It also clears the timezone,
which the firmware keeps outside the filesystem.

The integration tests run debug builds, including the current measurements
(see below): release builds have no usable console.

### Setups and lab files

The tests run with a setup: the device, how it is reached and powered, and
what plays the phone. The same tests run on any of:

| Watch | Phone | How |
|---|---|---|
| Emulator or native | Bumble, software controllers | a `CONFIG_NIMBLE_HCI_DRIVER` build, by default |
| Emulator or native | Bumble, on a dongle | `--bt-hci lab`: the lab's first dongle for the watch, its second for the phone |
| Watch, serial console | Bumble, on a dongle | the lab's watch, and its first dongle for the phone |
| Watch, serial console | CoreApp | `--phone coreapp` (not supported yet) |

The setup comes from the {doc}`lab file <../../pbl/lab>`, which describes
the hardware wired to this host and the rest of `pbl` uses too: the device
running the build's board (`--lab-device` picks another), its supply, and a dongle for the phone. Options on the
command line override it. A session on a watch holds the locks on all of
those ports while it runs, its supply's only when no `pbl power` session
holds it (see [](#current-measurement)). Tests that use neither the supply
nor a phone, such as the USB tests, hold only the device's serial port and
debug probe, `--flash-before` included.

```shell
pbl -b build-getafix itest --lab ~/pebble-lab.yaml --flash-before
```

The report starts with the setup, e.g. `setup: getafix, serial
/dev/tty.wchusbserial1, ppk2 auto at 3800 mV, phone bumble on
/dev/cu.usbmodem1101`. Tests that need what the setup lacks are skipped
with the reason, without touching the device: a test needs a phone when it
takes `phones`, and a power supply when it takes `power`.

### Connections

The harness reaches the watch through one or more connections, each
offering some of: the debug prompt, the log stream, and the Pebble protocol
(what the phone app speaks, used for input, screenshots and blob DB). Each
is served by the first connection that has it. By default the harness uses
the debug console; `--connection` replaces the default and
may be repeated:

| Connection                  | Prompt | Logs     | Pebble protocol |
| --------------------------- | ------ | -------- | --------------- |
| `serial:TTY[@BAUD]`         | yes    | yes      | yes (in frames) |
| `ble:WATCH[@CONTROLLER]`    | no     | no       | yes             |
| `devconn:HOST[:PORT]`       | no     | app only | yes             |

For example, a watch over Bluetooth through the phone app's developer
connection, with logs and the prompt over serial:

```shell
pbl itest --connection serial:/dev/tty.usbserial-1 --connection devconn:192.168.1.20
```

Tests that need something no connection offers are skipped, e.g. the
`prompt` fixture without a prompt.

The harness's own sessions tell the watch that the phone app supports
every protocol capability but settings sync, since nothing would answer
the watch's settings write-backs. `dut.set_phone_settings_sync(True)`
turns it on, for tests that answer them themselves.

### Bluetooth

Bluetooth goes through nRF52840 dongles running Zephyr's `hci_uart`
sample, an H4 controller on the dongle's USB serial port; see [](../emulation/emulator.md)
for building and flashing it. On macOS use the `cu.*` device.

`ble:` connects to the watch as the phone app would: it pairs (or encrypts
with the bond it keeps, in `~/.cache/pbl-itest`), then speaks the Pebble
protocol over reversed PPoGATT, through a controller
[Bumble](https://google.github.io/bumble/) drives. `WATCH` is the watch's
address, its advertised name, or `auto` for the first watch advertising;
the controller is a dongle's serial port, or `--ble-controller`:

```shell
pbl itest --connection ble:auto@/dev/cu.usbmodem1101 \
    --connection serial:/dev/tty.usbserial-1
```

Pairing has to be confirmed on the watch; the harness does it with the
prompt when another connection offers one, so list the serial connection
too. A phone bonded to the watch reconnects to it before the harness can:
turn its Bluetooth off. The harness keeps the connection parameters it
opens the link with and declines the watch's requests to change them:
those updates stall the watch's sending for seconds, and some fail and
drop the link.

An emulator or a native build with `CONFIG_NIMBLE_HCI_DRIVER` needs a controller
of its own (QEMU's fourth serial port, the native program's `-b`).
By default it gets Bumble's software controllers (`virtual`), two linked
in memory, one for the watch and one for the harness: they cover the host
stacks and the protocols above them, not a radio, and are what CI uses: it
runs the normal tests on a normal build and the PRF tests on a PRF build,
both with `CONFIG_NIMBLE_HCI_DRIVER`, so that tests needing a phone run too.
With real ones it takes two dongles, one for the watch and one for the
harness: the lab's (`--bt-hci lab`), or given on the command line:

```shell
pbl configure --board qemu_pebble/m33 -DCONFIG_NIMBLE_HCI_DRIVER=y pebble/apps/normal
pbl itest --bt-hci /dev/cu.usbmodem1101 --ble-controller /dev/cu.usbmodem1201
```

The watch's software controller has a fixed public address, so the watch
keeps its identity across resets. A dongle may have none, and the watch then
takes a random address on every boot: `--bt-addr ADDRESS` gives it a random
static one (its two top bits set) for the whole run, e.g.
`--bt-addr C0:00:00:00:00:01`.

Tests that need a phone take the `phones` fixture: `phones()` makes the
setup's phone, and `connect()` pairs and opens the Pebble protocol session
(`phone.pebble`), confirming the pairing on the watch. `pair()` connects
too, but leaves the pairing to the test: `number()` is the code the phone
shows, `answer()` the phone's answer and `result()` whether it paired,
while `pebble_harness.pairing` reads the watch's prompt (`pebble bt pairing`)
and answers it. A Bumble phone can also be another phone to the watch,
`phones(address=...)`, with a bond of its own, and host the PPoGATT
service itself, `phones(ppogatt="forward")`, instead of using the one the
watch hosts; tests that ask for these skip on other phones. It can also
ask for another ATT MTU (`mtu=23`), grant the watch's connection
parameter updates (`accept_parameters=True`), serve another PPoGATT
meta characteristic (`forward_meta=...`), and get its PPoGATT Acks to
the watch late, as over a link with peripheral latency
(`late_acks=LateAcks(...)`); its `link` reads the watch's
GATT characteristics, resets the PPoGATT session and records the
parameters the watch asks for.
`pebble_harness.firmware` installs a firmware bundle through a phone, as
the phone app does:

```python
def test_version(phones):
    phone = phones().connect()
    assert phone.watch_version().version_tag
```

`phone.inbox` keeps every message the watch sends the phone, from the
start of the session; `mark()` and `wait(endpoint, match, timeout, since)`
work as the log's do, and `phone.send(endpoint, payload)` sends raw
payloads. `pebble_harness.blobdb` writes blob DB records and timeline
items as the phone app does. The `bluetooth/test_*_endpoints.py` tests
cover the Pebble protocol endpoints the watch serves the phone this way.

A Bumble phone runs Android by default. `phones(os="ios")` makes it an
iPhone instead: its app tells the watch it runs on iOS, and its GATT
server hosts the Apple Notification Center Service (`phone.ancs`), the
Apple Media Service (`phone.ams`) and Device Information, all from
`harness.ble.apple`. `ancs.post()` posts a notification, which
`modify()` and `remove()` change or withdraw, and `ancs.requests` keeps
the Control Point commands the watch wrote, notification actions among
them (`wait_action()`). `ams.play()`, `set_playback()`, `set_volume()`
and `set_queue()` drive the media player, and `ams.commands` keeps the
remote commands the watch sends. While a phone is connected, the
harness's own Pebble protocol sessions say they run on no known OS, or the
watch would treat them as an Android app's and give them what is the
phone's (e.g. the music).
The `iphone` fixture of `bluetooth/` is an iPhone the watch subscribed to;
`bluetooth/test_ancs.py` and `bluetooth/test_ams.py` use it.

### Other applications

The tests are for the firmware, `pebble/apps/normal`, unless they say
otherwise: one for other applications, such as the recovery firmware or a
sample, names them with the `application` marker, as their directories in
the tree, and only runs on a build of one of them:

```python
pytestmark = pytest.mark.application("samples/third_party/nimble/hfp_hf")
pytestmark = pytest.mark.application("pebble/apps/normal", "pebble/apps/prf")
```

```shell
pbl -b build-hfp configure --board qemu_pebble/m33 samples/third_party/nimble/hfp_hf
pbl -b build-hfp itest classic
```

Such an application has the shell without the firmware's commands, so the
harness only expects it to answer `help`, and its tests drive it with the
commands of its own (`dut.prompt()`) and follow what it prints
(`dut.wait_for_log()`).

`classic/` tests the hands-free sample that way, against a phone over
Bluetooth Classic, `harness.ble.classic.ClassicPhone`: it pages the device,
pairs with it and keeps its link key, and has the audio gateway side of
hands-free (`connect_handsfree()`), which rings (`ring()`), follows a call
(`call_active()`, `call_ended()`) and keeps what the device asks of it
(`wait_request()`). The software controllers do Classic for it: connections,
pairing, link keys and encryption, but no audio.

On a device the phone needs a controller that does Classic, which the
nRF52840 dongles do not: a dual-mode USB dongle Bumble has a driver for,
named by its Bumble transport:

```shell
pbl -b build-hfp configure --board obelix@pvt samples/third_party/nimble/hfp_hf
pbl -b build-hfp itest --flash-before --ble-controller usb:2357:0604 classic
```

### Results

Everything a run produces goes to `BUILD/itest` (or `--results-dir`):

- `junit.xml`: the report
- `device.log`: the dehashed log of the whole session, with a header at
  the start of each test
- `<test>/device.log`: each test's slice of it
- `<test>/*.actual.png`, `*.diff.png`: screenshots and, on a mismatch, the
  differences
- `<test>/failure.png`: the screen when a test failed; the tail of the log
  is added to the failure report too
- `<test>/<name>.json`, `<name>.csv`: current measurements
- `<test>/rerun1/`, ...: the same files for each rerun of a test marked
  `flaky` (pytest-rerunfailures)
- `qemu.log`, `uart1.log`, `flash.log`: the emulator's and the flasher's
  output
- with `-n`, the session-wide files are in a directory per worker (`gw0`,
  `gw1`, ...)

## Selecting tests by device

Tests declare where they apply with markers, and those that do not apply to
the build under test are deselected:

- `boards("obelix", "qemu_pebble/m33")`: the board, with its core but
  without revision
- `platforms("emery")`: the platform, covering its emulated board too
- `device_types("hardware")`: `qemu` or `hardware`
- `requires_config("CONFIG_TOUCH")`: Kconfig symbols that must be set

The names are also keywords, so `-k obelix` selects tests declared for
obelix. `--board` selects for another board than the build's, e.g. to see
what would run on one without a build for it:

```shell
pbl itest --collect-only -q --board obelix --device-type hardware
```

CI runs with `--integration`, which also honours `integration_boards`: a test
marked `integration_boards("qemu_pebble/m33", "getafix@dvt2")` runs anywhere it
applies, but CI runs it only on qemu_pebble/m33, as Emery and Gabbro, and on
the lab's getafix@dvt2 (a board, or a board at a revision); `integration_boards()` keeps it out of CI. Use it
for tests that do not depend on the board, or that take too long for every
pull request.

The lab's watches run the suite on each nightly, normal and recovery
firmware, before it is published: a nightly that fails it is not published. A run is
cancelled when a watch takes none of its tests within an hour, as when its
lab runner is down. A
maintainer can also run it on a branch, tag or commit of the repository with
`gh workflow run hw-itest.yml -f ref=<ref>`, or on a pull request by adding
the `ci:hw-itest` label. Always dispatch from `main` (the default): the lab
runners only accept the workflow from `main`. Each time the
label is added, the pull request runs once more. The run
executes the pull request's own code on the lab machine, so review all of
it first, including tooling and Python requirements. On someone else's
pull request, approve the head commit before adding the label: a label
from anyone other than the author is refused unless they approved the
commit that would run.

Each run first switches the watch's supply off with `pbl power off`, ending
any `pbl power` session left on the watch, so that the tests power it
themselves.

The markers are in `harness/plugin.py`; they are strict, so a new one must
be added there.

## Writing a test

Tests are grouped by area in subdirectories of a root: the OS's in
`tests/integration` (`usb`, `classic`), the application's in
`pebble/tests/integration` (`system`, `ui`, `notifications`, `voice`,
`bluetooth`, `power`, `prf`). A test asks for the fixtures it needs:

```python
from pebble_harness.ui import Button


def test_settings(ui, snapshot):
    ui.press(Button.SELECT)
    ui.wait_idle()
    ui.press(Button.SELECT)
    image = ui.wait_idle()
    assert ui.top_window() == "Settings"
    snapshot.assert_match(image, "settings")
```

The fixtures:

- `dut`: the launched device. `dut.prompt(cmd)` runs a prompt command,
  `dut.protocol` is a libpebble2 connection, `dut.wait_for_log(regex,
  since=dut.logs.mark())` waits for a log line, and `dut.reset()` restarts
  the firmware.
- `ui`: input and screen helpers, starting from the watchface: `press`,
  `long_press`, `hold`, `swipe`, `tap` (QEMU only), `screenshot`,
  `wait_idle` (until the screen stops changing), `window_stack`,
  `modal_stack`, `top_window`, `launch_app`, `set_time` and `go_home`.
- `prompt`: `dut.prompt`, skipping the test when there is no prompt. The
  commands the harness itself sends are spelled for the build's console,
  the shell or the older prompt (`harness/commands.py`); `dut.command()`
  gives them to tests.
- `snapshot`: screenshot comparison, below.
- `power`: current measurement, below.
- `build`: the build under test (`board`, `platform`, `config`).

`pebble_harness.notifications` inserts notifications as the phone app
would, and `pebble_harness.voice.VoicePhone` answers dictation sessions
(`pebble voice start` on the shell) as the phone app would, recording the audio
frames it receives.

The launched device is shared by the whole session by default; for a fresh
boot per test (or module) pass `--dut-scope function` (or `module`). The
emulator's clock starts at a fixed time (`--qemu-rtc`) so that screens are
reproducible.

## Screenshot comparison

`snapshot.assert_match(image, name)` compares a screenshot with
`pebble/tests/integration/golden/<board>/<platform>/<test module>/<name>.png`,
the board with its
core, as `qemu_pebble/m33`. Screenshots are the framebuffer
as the firmware renders it, taken over the Pebble protocol when a
connection carries it and from the emulator's display otherwise.

To create or update golden images, run the tests with `--update-golden` and
review the new images before committing them:

```shell
pbl itest --update-golden -k settings
```

Golden images are per board and platform, as a board may be built for more
than one platform, and a real watch renders what its own
settings say: e.g. the status bar clock follows its timezone and 12/24h
preference. Parts of the screen that legitimately change can be left out
with `mask`,
a list of `pebble_harness.snapshot.Region(x, y, w, h)`; `tolerance` allows
small per-channel differences and `max_diff_pixels` a number of differing
pixels.

(current-measurement)=

## Current measurement

Power tests use a Nordic Power Profiler Kit II as a source meter: it
replaces the battery and supplies VBAT, so the harness can also power the
watch on and off. Connect the PPK2's VOUT and GND to the battery terminals,
and give it as the device's supply in the lab, or pass its port with
`--ppk2`. A PPK2 shows up as two serial ports of which only one answers;
`auto` finds it:

```shell
pbl -b build-obelix itest --device-serial /dev/tty.usbserial-1 \
    --ppk2 auto --voltage 3800 power
```

The supply supplies `--voltage`, else the device's `voltage` in the lab;
with neither, the session fails rather than pick one. When a `pbl power`
session (see {doc}`/pbl/power`) already holds the supply, the harness
drives it through that session rather than waiting for it, provided it
supplies that voltage; at another voltage the session fails before it
starts, and the supply is left as it is.

With a PPK2 the harness powers the watch on before the session, and
`dut.reset()` power-cycles it. `power.measure_idle(name)` measures the watch
as if it were unplugged: the console stops listening
(`console rx_disable`), which lets the firmware sleep as a release build
would, and the harness drops its connections for the duration. The watch
is left to settle, then measured for 60 s, then the harness reconnects:

```python
def test_idle(ui, power):
    ui.go_home()
    m = power.measure_idle("idle")
    assert m.mean_ua < LIMIT_UA, m
```

The harness drives the supply through `pbl.power` (see {doc}`/pbl/power`),
so a lab's supply of any type that measures serves the power tests.

`power.measure(name)` measures the duration of a `with` block instead,
connections and all. A measurement has `mean_ua`, `min_ua`, `max_ua`,
`percentile_ua(q)`, `charge_uah` and `energy_uwh`, and is saved in the
test's results as `<name>.json` (the summary) and `<name>.csv` (1 ms
averages); record them with `record_property` to have them in the JUnit
report. A measurement that lost samples fails rather than report a wrong
figure.

The power tests measure TicToc idling in airplane mode. They wipe the watch
first (`dut.wipe()`), so run them on a test watch. Each passes within 10% of
the board's nominal figure in `power/test_idle.py`, measured at 3.8 V (15% on
asterix, whose units differ more), and
one out of range is rerun once; update the nominals when a change moves them
on purpose. Boards without nominals record their figures with a warning.
Advertising current is not measured: scans from phones and computers nearby
add scan responses to it, so it depends on where the watch is.

## Recovery firmware

The tests in `bluetooth/` run on both firmwares: pairing, with the phone's
name and the code on the watch's prompt, confirmed or declined on either
side or left to time out, and the Pebble protocol over either PPoGATT.
The tests in `prf/` cover what else a PRF release is checked for: the
Getting Started screen and the phone's name on it, a second phone taking
over the single bond,
installing the normal firmware from the phone and "Reset to PRF" from it,
the backlight timeout, turning off after 10 minutes unplugged and
unconnected (not while a phone or a charger is connected), the low battery
screen, and the current connected and off. On the emulator
the screens are compared with golden images, the backlight is timed on the
display, and `dut.set_battery()` sets the emulated battery's charge and
charger; on a watch the current is measured with a PPK2, the backlight
timed on it, and the low battery screen shown by powering it at 3.5 V.

Installing the firmware takes a normal build of the same board, bundled:

```shell
pbl -b build-main configure --board qemu_pebble/m33 pebble/apps/normal
pbl -b build-main build bundle
pbl -b build-prf configure --board qemu_pebble/m33 -DCONFIG_NIMBLE_HCI_DRIVER=y pebble/apps/prf
pbl -b build-prf build qemu_image_micro qemu_image_spi
pbl -b build-prf itest --no-build --bt-hci virtual --main-build "$PWD/build-main"
```

The emulator has no bootloader, so it only checks the transfer. A watch
installs it, boots it, and goes back to PRF when the phone asks; it has to
be running PRF to start with, as set up for a release check (the
bootloader and PRF alone on the flash). `--flash-before` sets that up: on a
watch whose bootloader boots firmware slots, it erases their headers, so
PRF runs as the fallback; on asterix, `pbl run --provision` writes PRF to
its partition and erases the firmware, so the bootloader copies PRF in. The idle shutdown
tests take about 12 minutes each, so CI does not run them.

Left for a person: the Back+Up+Select hold that reboots into PRF,
charging a watch, the MFG menu's tests (checked in the factory), and the
phone apps themselves.

## Apps

`bluetooth/test_app_install.py` has the phone send the watch an app built
with the app SDK, and expects it to run: the app is the fixture
`pebble/tests/sdk/fixtures/app`, whose log line the test waits for. It
takes the app's bundle
({doc}`../../sdk/flexible_apps`), out of which it makes the pbw for the
watch as the app store does: with the binary of the firmware's ABI
(`CONFIG_PLATFORM_ABI`), and then with one of another ABI, which the watch
has to refuse.

```shell
pbl itest --no-build --bt-hci virtual --app-bundle "$PWD/build-app/app.pbb" \
    pebble/tests/integration/bluetooth/test_app_install.py
```

Without `--app-bundle` the tests are skipped. {doc}`../../sdk/platforms`
has how to build the SDK and the app.

## USB

The tests in `usb/` check the USB device stack and the board's controller
through the USB test function (see {doc}`/subsystems/usb`), from the host's
own USB stack with [pyusb](https://pyusb.github.io/pyusb/) and libusb. They run on a build of the `samples/subsys/usb/test`
sample, not the firmware, on the lab's board for it, its USB device port
connected to the host; builds without `CONFIG_USB_TEST` deselect them:

```shell
pbl -b build-usb configure --board sf32lb57_dpi_hdk samples/subsys/usb/test
pbl -b build-usb build
pbl -b build-usb itest --flash-before usb
```

They cover the descriptors, control transfers of every length around the
packet size of endpoint 0, short ones and zero-length data stages, requests
that stall and the next one after them, bulk loopback around packet
boundaries and zero-length packets, the source's and the sink's patterns
and throughput (recorded as `source_kbps` and `sink_kbps`), the interrupt
endpoint, halting and clearing bulk endpoints without losing data, setting
the configuration to 0 and back, and bus resets. The `usb_target` fixture
finds the device on the bus by the build's vendor and product IDs, and
`usb_function` gives each test the function configured, its counters
cleared (`harness.helpers.usb`).

`usb/test_msc.py` checks the mass storage function on a build of the
`samples/subsys/usb/msc` sample, its RAM disk with a FAT file system:

```shell
pbl -b build-msc configure --board sf32lb57_dpi_hdk samples/subsys/usb/msc
pbl -b build-msc build
pbl -b build-msc itest --flash-before usb/test_msc.py
```

Through pyusb (`usb_msc`, `harness.helpers.msc.BulkOnly`), it drives the
transport and the SCSI commands: the inquiry, capacity and mode data, writes
read back in and across the transfer buffers, sectors out of range, unknown
commands, the residue when the host expects or sends more, phase errors, invalid CBWs
that keep both endpoints halted until a reset, a reset in the middle of a
read, ejecting and loading, and the throughput (`msc_read_kbps`,
`msc_write_kbps`). These take the interface from the host's own driver,
which libusb does on Linux but not on macOS, where they are skipped. On
macOS, `host_disk` (`harness.helpers.msc.HostDisk`) finds the disk the device
becomes by its USB location from the lab file, and the tests mount it with
`diskutil`, read `README.TXT`, write a file and read it back after mounting
it again (`host_write_kbps`, `host_read_kbps`), and eject it. macOS does not
mount new disks while the screen is locked: those tests are then skipped. A
build with `-DCONFIG_SAMPLE_READ_ONLY=y` checks the read-only disk instead.

(integration-test-roots)=

## Test roots

The integration test roots are listed under `tests.integration` in
`pbl.yml`, the harness's first. `pbl itest` runs them in one pytest
session, with each on the Python path. A root's `conftest.py` loads its
plugin, e.g. `pebble/tests/integration/pebble_harness/plugin.py`, which
holds its fixtures (`ui`, `snapshot`, `phones`, `main_bundle`) and
implements the harness's hooks (`harness/hooks.py`) for its application:
closing what it shows at boot, confirming a pairing on the device and
leaving a screenshot of a failure.

## Extending the harness

- A new connection backend is a `Connection` subclass in a module of
  `harness/connections`, with its `scheme` and `capabilities`; it is picked
  up by `--connection SCHEME:ADDRESS`.
- A new kind of device is a `DeviceAdapter` subclass in `harness/device`,
  registered in `harness/device/factory.py`.
- Helpers built on the device go in `harness/helpers`, with a fixture in
  `harness/fixtures.py`; those built on an application go in its root's
  plugin, as `pebble/tests/integration/pebble_harness`.
- What the harness does differently with an application, at boot, when a
  pairing is to be confirmed or when a test fails, its root's plugin does
  in the hooks of `harness/hooks.py`.
