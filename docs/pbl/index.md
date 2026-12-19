# The `pbl` CLI

`pbl` is the developer command line for this repository: it configures and
builds the firmware, puts the result on a device or an emulator, and hosts
the operational commands around that.

It is a Python package, installed along with the rest of the project's
dependencies (see the {doc}`../getting_started/index`):

```shell
pip install -r requirements.txt
```

After that `pbl` is on the `PATH` whenever the virtual environment is
active. Run it from anywhere inside the checkout:

```shell
pbl configure --board asterix pebble/apps/normal
pbl build
pbl run
```

`pbl --help` lists every command, grouped; `pbl <command> --help` shows one
command's own options.

## Commands

| Build | Device | Pebble application |
| --- | --- | --- |
| {doc}`configure` | {doc}`run` | {doc}`bundle` |
| {doc}`build` | {doc}`console` | {doc}`sdk` |
| {doc}`menuconfig` | {doc}`debug` | {doc}`feed` |
| {doc}`clean` | {doc}`debugserver` | {doc}`image_resources` |
| {doc}`test` | {doc}`emulator` | {doc}`image_recovery` |
| {doc}`itest` | {doc}`erase` | |
| {doc}`samples` | {doc}`lab` | |
| {doc}`modules` | {doc}`power` | |

The Pebble application's commands are extension commands, declared in
`pbl.yml` and kept in `pebble/tools/pbl_commands/` ({doc}`extending`).

## Shared options

These options are accepted by every command, before or after the command
name:

- `-b, --build-dir DIR` — use a different build directory. It defaults to
  the one `pbl.yml` names (`build/`, or `build-test/` for `pbl test`), and
  `PBL_BUILD_DIR` overrides that in turn.
- `--dry-run` — print the commands that would run instead of running them.
- `--lab FILE` — the {ref}`lab file <pbl-lab-file>` describing the
  hardware wired to this host, which device commands take their ports
  from. It defaults to `$PBL_LAB`, else `~/.config/pbl/lab.yaml`.
- `--device NAME` — the lab's device to use, when several run the build.

Separate build directories let several boards be built side by side:

```shell
pbl -b build-qemu configure --board qemu_pebble/m33 pebble/apps/normal
pbl -b build-asterix configure --board asterix pebble/apps/normal
pbl -b build-asterix run
```

## Where its knowledge comes from

`pbl` holds no facts about the checkout of its own:

- The **workspace** is wherever `pbl.yml` is, found by walking up from the
  current directory: PebbleOS, or an application of its own repository. That
  file lists the modules, the repositories fetched for the builds that need
  them ({doc}`modules`), and names the build and test directories.
- The **build** is read back from its own byproducts: `.config` for every
  `CONFIG_` symbol, `CMakeCache.txt` for the board, the application and the
  project name the artifacts are named after. Configuring is therefore the
  only way to tell `pbl` about a build, and reconfiguring is enough to
  change its mind.
- The **board** contributes the rest through `boards/<board>/<board>.yml`:
  its revisions and the binary runners it supports.

(pbl-runners)=

## Runners

Device commands reach their target through a binary runner: a watch, or a
program on the host running the firmware, such as the emulator. A board
lists the runners it supports in its manifest, and for each command the
first one that can handle the build and the command is the default, so a
board can be flashed with one runner and debugged with another;
`-r/--runner` picks another.

| Runner | Boards | Operations |
| --- | --- | --- |
| `openocd` | asterix, stm32h747i_disco, nucleo_g431rb, rpi_pico2_w | flash (with resources), erase, debug, debugserver |
| `nrfutil` | asterix, nrf52840dk, nrf52dk, nrf54l15dk, nrf54lm20dk | flash (with resources), erase |
| `sftool` | obelix, getafix, sf32lb57_dpi_hdk | flash (with resources), erase |
| `jlink` | pac55723evk1 | flash, debug, debugserver |
| `probe-rs` | asterix, obelix, getafix, stm32h747i_disco, nucleo_g431rb, nrf52840dk, nrf52dk, nrf54l15dk, nrf54lm20dk, rpi_pico2_w | debug, debugserver |
| `phone` | asterix, obelix, getafix | flash (always with resources) |
| `qemu` | qemu_* | run, debug, debugserver |
| `native` | native_* | run, debug |
| `wasm` | native_*/wasm | run |

For the OpenOCD runner, the probe and target configuration lives in the
board's `support/openocd.cfg`, and how to write files such as the resources
to the external flash and erase ranges of it, in `support/flash.cfg`. A
`pbl_shutdown` proc in `support/openocd.cfg` runs before OpenOCD shuts down,
e.g. to leave the target at baseline power.

The `nrfutil` runner needs a J-Link probe. To write files such as the
resources to the external flash it takes
the external flash configuration from the board's
`support/nrfutil_ext_mem.json`.

The `sftool` runner takes the chip from the board's `support/sftool.yml`.

The `probe-rs` runner needs [probe-rs](https://probe.rs). It takes the
chip from the board's `support/probe-rs.yml`. Some platforms have a
serial-based debugger, e.g. over the programmer's debug UART: give its
port with `--tty`. `--probe` picks one of several debug probes. Both
default to the lab's device, see {doc}`lab`. Where
probe-rs misreports the flash region to GDB, the file's `gdb-flash` gives
it, so that GDB sets hardware breakpoints there.

The `jlink` runner needs the SEGGER J-Link software and a J-Link probe. It
takes the device, as J-Link names it, from the board's `support/jlink.yml`,
with its optional `interface` (SWD by default) and `speed` in kHz (4000 by
default). `--probe` takes the serial number of one of several probes.

The `phone` runner needs no programmer: it goes through the Pebble app's
Developer Connection, at the phone address given with `--address`. It needs
libpebble2.

```{toctree}
:hidden:
:caption: Build

configure.md
build.md
menuconfig.md
clean.md
test.md
itest.md
samples.md
modules.md
```

```{toctree}
:hidden:
:caption: Device

run.md
console.md
debug.md
debugserver.md
emulator.md
erase.md
lab.md
power.md
```

```{toctree}
:hidden:
:caption: Pebble application

bundle.md
sdk.md
feed.md
image_resources.md
image_recovery.md
```

```{toctree}
:hidden:

extending.md
```
