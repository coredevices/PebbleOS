# Applications

PebbleOS is the kernel, the drivers, the subsystems and the libraries. What
runs on top of it is an application: the code that provides `main()`, built
against PebbleOS from its own directory. The watch firmware under `pebble/`
is one, and so is anything else, from a driver test to a product that is
not a watch.

## A minimal application

`samples/hello_world` is the smallest one:

```text
samples/hello_world/
  CMakeLists.txt
  src/main.c
```

```cmake
cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS $ENV{PEBBLEOS_BASE})
project(hello_world)

target_sources(app PRIVATE src/main.c)
```

```c
#include <stdio.h>

int main(void) {
  printf("Hello World! %s\n", CONFIG_BOARD_TARGET);

  return 0;
}
```

`find_package(PebbleOS)` configures the build for the board, adds PebbleOS
and defines `app`, the library the application's sources go to. It comes
before `project()`, as it also selects the toolchain. The image is linked
once the application's `CMakeLists.txt` has been read, so the application
can use every `pbl_*` helper described in {doc}`cmake`.

## Building and running

{doc}`../../pbl/configure` takes the application's directory:

```shell
pbl configure --board qemu_pebble/m33 samples/hello_world
pbl build
pbl run
```

The message goes to the console once, at boot. Attach {doc}`../../pbl/console`
from another shell, then restart the emulator with `system_reset` in the
QEMU monitor:

```text
*** Booting PebbleOS v4.47.0 ***
Hello World! qemu_pebble/m33
```

Plain CMake needs to be told where PebbleOS is, with the `PEBBLEOS_BASE`
environment variable or with `-DPebbleOS_DIR=`:

```shell
cmake -B build -GNinja -S samples/hello_world -DBOARD=qemu_pebble/m33 \
  -DPebbleOS_DIR=$PWD/cmake
cmake --build build
```

The image is `pebbleos.elf`, `.hex` and `.bin` in the build directory,
whatever the application calls its project.

An application can also be written in Rust; see {doc}`rust`.

## Before main()

The kernel brings the system up before it calls `main()`, on the main
thread: logging and the task watchdog are running, when enabled
(`CONFIG_LOG`, `CONFIG_TASK_WDT`), and every device the board defines has
been initialized (see {doc}`../../drivers/device_model`).
`main()` may return; the other threads go on.

The kernel and the task watchdog call a few functions an application may
override, to decide what a failure does. Their defaults log and reset:

| Function | Called when |
| --- | --- |
| `pbl_fatal_error_handler()` | An assertion or a panic stops the system |
| `pbl_heap_oom_handler()` | An allocation that must not fail does |
| `pbl_kernel_syscall_exit()`, `pbl_kernel_syscall_fault()` | A syscall made from unprivileged code returns, or is given bad arguments |
| `pbl_task_wdt_stalled()`, `pbl_task_wdt_recovered()`, `pbl_task_wdt_expired()` | A watched thread stops making progress |

## Configuration

An application configures PebbleOS with files in its own directory, applied
on top of the board's defconfig (see {doc}`kconfig`):

| File | Purpose |
| --- | --- |
| `prj.conf` | What the application enables on every board |
| `prj_<variant>.conf` | What a variant (`--variant`) adds |
| `boards/<board>.conf` | What it enables or tunes on one board |
| `boards/<board>_<variant>.conf` | The same, for one variant only |
| `boards/<board>_<core>.conf` | The same, for one core of the board; `<board>_<board variant>.conf` for one board variant, `<board>_<core>_<board variant>.conf` for both |
| `Kconfig` | The application's own options |
| `roles.yml` | The device of each role, over the board's; see {ref}`devicetree-roles` |
| `boards/<board>.roles.yml` | The same, on one board |
| `boards/<board>_<core>.roles.yml` | The same, on one core of the board, and likewise for a board variant |
| `app.overlay` | Changes to the board's devicetree; see {ref}`devicetree-overlays` |
| `boards/<board>.overlay` | The same, on one board |
| `boards/<board>_<core>.overlay` | The same, on one core of the board, and likewise for a board variant |

An application with a `Kconfig` makes it the root of the configuration
tree: it defines its options and sources PebbleOS's with
`source "Kconfig.pebbleos"`. Defaults it gives before that line take
precedence over PebbleOS's own.

Driver classes, subsystems and optional kernel features are off unless
the application asks for them, e.g. `CONFIG_SENSOR_ACCEL=y` or `CONFIG_BT=y`: a
board's defconfig only selects its SoC, boot chain and console
UART, so `hello_world` builds little more than the kernel. Even the
console is the application's choice: `hello_world` enables it, and
`printf()` on it, with `CONFIG_CONSOLE=y` and `CONFIG_CONSOLE_STDOUT=y` in its
`prj.conf`. The drivers follow from the board's {doc}`devicetree`, and the buses and supplies they use from the drivers.
What an application does with the hardware, such as the firmware's
backlight levels on `obelix`, goes in the application's
`boards/obelix.conf`.

The firmware is built the same way, from `pebble/CMakeLists.txt`, and its
configuration follows the same layout: `pebble/prj.conf`,
`pebble/prj_normal.conf`, `pebble/prj_prf.conf`, `pebble/boards/` and
`pebble/Kconfig`.

(application-images)=

## Boards, drivers and bindings of a workspace

A repository says what it brings to a build, besides sources, in the
`build` section of its `pbl.yml`. PebbleOS does, and so can the
application of a repository of its own
({ref}`pbl-application-workspace`) and the modules of its workspace
that are always fetched:

```yaml
build:
  boards:
    root: boards
  dt:
    root: dts
    include: include
    bindings: dts/bindings
    binding-patches: dts/patches
    map: [drivers]
  drivers:
    classes: [drivers]
```

| Key | What is there |
| --- | --- |
| `boards.root` | Boards, a directory each, laid out as the ones of PebbleOS: manifest, `defconfig`, `Kconfig`, devicetree, `roles.yml`, `support/`. A board is built for by its name, which no two repositories can both have |
| `dt.root` | Devicetree files the boards and overlays include |
| `dt.include` | Headers they include, such as `dt-bindings/` constants |
| `dt.bindings` | Bindings for what upstream does not describe, with a `vendor-prefixes.txt` for the prefixes it lacks |
| `dt.binding-patches` | Patches to the upstream bindings, indexed in a `patches.yaml` |
| `dt.map` | Where driver specifications, `*.dtmap.yaml`, are looked for; see {doc}`devicetree` |
| `drivers.classes` | Where device classes, `*.class.yaml`, are looked for |

Every key takes a path or a list of them, relative to the repository, and
all are optional: a repository brings only what it says. A module only
takes part when the manifest gives it `fetch: always`, as it has to be
there before the build is configured.

The sources of drivers build with what brings them, the application's
with the application, and their options come from its `Kconfig`. The
headers of a class or a driver, which the code generated from the
devicetree includes, are added with `pbl_include_directories()`, not to
the application alone.

An application kept in PebbleOS, as the samples, has no manifest of its
own: driver specifications and classes anywhere in its directory are
found.

Bindings and patches take no part in the build. They are checked, with the
devicetree of the build or of every board, by the validator of PebbleOS:

```shell
tools/devicetree/validate.py --app <application> build/devicetree/board.dtb \
    --bindings <application>/dts/bindings/<binding>.yaml
```

## Images

A build flashes images: the application, and those it boots with, such as
a bootloader. An application adds one from an Intel HEX file placed in a
partition of the flash it runs from:

```cmake
pbl_image(bootloader HEX bootloader.hex PARTITION bootloader)
```

What the file has in that flash has to fall in the partition; what it has
elsewhere, such as RAM, is left out. Images flash in the order added, the
application last, and the build lists them in `images.yaml`. The first is
the one the boot ROM starts, so what the ROM reads to start it is flashed
with it. `pbl run` flashes them all, or those given with `--image`.

A bootloader may expect the application's image in a format of its own,
such as with a header ahead of it. The application then defines
`pbl_app_image(INPUT OUTPUT)`, which adds the command making `OUTPUT`, the
image flashed and bundled, from `INPUT`, the plain one (`pebbleos.raw.hex`
or `pebbleos.raw.bin`):

```cmake
function(pbl_app_image input output)
  add_custom_command(OUTPUT ${output}
    COMMAND add_header ${input} ${output}
    DEPENDS ${input} VERBATIM)
endfunction()
```

## Other files

An application builds files along with its image with
`pbl_firmware_artifacts(<files>...)`, and places one in a flash partition of
the QEMU SPI flash image (`qemu_image_spi`) with
`pbl_qemu_spi_flash_add(<partition> <file>)`. The firmware does both with
its system resource pack, in `pebble/cmake/bundle.cmake`.
