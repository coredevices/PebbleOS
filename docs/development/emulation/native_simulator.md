# Native simulator

The native simulator builds PebbleOS as an ordinary program for the machine
you are working on, Linux or macOS, with a window standing in for the
watch. It boots in a fraction of the time the emulator takes, and runs
under the host's own debugger, sanitizers and profilers. CI builds it on
both hosts and boots it to the launcher on every change, and the
{doc}`integration tests <../tests/integration>` run against it.

## What is simulated

The simulator reproduces a platform, but not an architecture:

The platform
: The `native` board is built for a platform: its display, its buttons and
  touchscreen if it has one, and the same firmware services, UI and apps
  built into the firmware. Emery is the default; pick another one with
  `-DCONFIG_PLATFORM_<NAME>=y`.

  | Platform | Option | Display |
  | --- | --- | --- |
  | Flint, Pebble 2 Duo | `CONFIG_PLATFORM_FLINT` | 144 × 168, black and white |
  | Emery, Pebble Time 2 | `CONFIG_PLATFORM_EMERY` | 200 × 228, color, touch |
  | Gabbro, Pebble Round 2 | `CONFIG_PLATFORM_GABBRO` | 260 × 260 round, color, touch |

Not the architecture
: The firmware is compiled for the host CPU, with the host compiler and C
  library, and the kernel runs its threads on host threads. That is what
  makes it fast and debuggable. Third-party apps are ARM code, which an
  {ref}`interpreter <native-third-party-apps>` runs.

Below the platform, each driver has a host implementation:

| Device | In the simulator |
| --- | --- |
| Display, buttons, touchscreen | An SDL window, the keyboard and the mouse |
| Serial console | The terminal, or a TCP port |
| External flash | A file, kept across runs |
| RTC | The host clock |
| Accelerometer | A watch lying still, face up |
| Battery | Fixed values |
| Ambient light | Always dark |
| Vibration | Does nothing |
| Microphone | Silent |
| Bluetooth | A fake controller, or a real one over an HCI UART |
| Ethernet | A Linux TAP interface |
| Wi-Fi | A Linux wireless interface |

Log messages are not hashed in native builds, so the console shows them
without a dictionary.

## Building and running

Install a host C compiler and [SDL2](https://www.libsdl.org), both part of
the dependencies in the {doc}`../../getting_started/index`. Then configure,
build and run it, here for Emery, and then for Gabbro:

```shell
pbl configure --board native pebble/apps/normal
pbl build
pbl run

pbl configure --board native -DCONFIG_PLATFORM_GABBRO=y pebble/apps/normal
```

{doc}`../../pbl/run` starts `build/pebbleos`, which can also be run by
hand.

A reset of the watch restarts the process.

## Interacting

### Buttons and touch

| Key | Button |
| --- | --- |
| Up | Up |
| Down | Down |
| Right, Enter, Space | Select |
| Left, Backspace, Escape | Back |

`L` toggles showing the colors as a watch's panel does in sunlight, as
measured for the color picker's "Sunlight" palette, rather than the exact
colors the firmware draws.

The mouse drives the touchscreen: click and drag, or scroll with the wheel
or two fingers on a trackpad, which drags a finger from the pointer.

From a shell, {doc}`../../pbl/emulator` taps, swipes and captures the
screen, and {doc}`../../pbl/feed` feeds phone data, over the Pebble protocol
in a session on the console port {doc}`../../pbl/run` serves next to the
terminal.

### Console

The terminal is the watch's serial console: logs go there, and the shell is
always listening, with log lines printing above its prompt. `Ctrl-\` quits.

### Options

`build/pebbleos` takes these options, given to {doc}`../../pbl/run` after
`--`:

- `-f FILE`: file backing the external flash, `pebbleos-flash.bin` in the
  current directory by default, and in the build directory with
  {doc}`../../pbl/run`. It keeps the watch's state across runs.
- `-r FILE`: system resources installed at boot, the ones from the build by
  default.
- `-s N`: window scale factor.
- `-t SECONDS`: quit after that long.
- `-c PORT`: serve the console on a TCP port, one client at a time, instead
  of the terminal. Its output still goes to stdout.
- `-C PORT`: serve the console on a TCP port and on the terminal. A phone
  opens its Pebble protocol session there. {doc}`../../pbl/run` serves it on
  12345.
- `-p PORT`: serve the QEMU serial protocol on a TCP port, which drives the
  simulated hardware: battery, sensors, microphone.
  {doc}`../../pbl/run` serves it on 12344.
- `-b PORT|DEVICE`: with `CONFIG_NIMBLE_HCI_DRIVER`, connect the Bluetooth HCI
  UART to an H4 controller: a TCP port on the local host (e.g. Bumble's
  `tcp-server` transport) or a serial device, such as an nRF52840 dongle
  running `hci_uart`, as described for the {doc}`emulator <emulator>`.
- `-s PORT|DEVICE`: with `CONFIG_UART_POSIX_SERIAL`, connect the general
  purpose UART, which an application talks to a peer on the host with, to a
  TCP port on the local host or a serial device.
- `-a ADDRESS`: with `CONFIG_NIMBLE_ID_ADDR_POSIX`, the random static Bluetooth
  address the watch uses (`XX:XX:XX:XX:XX:XX`, its two top bits set) instead
  of its controller's.
- `-e IFNAME`: attach the Ethernet controller to this Linux TAP interface,
  which must exist; the link is up while it is attached.
- `-w IFNAME`: attach the Wi-Fi controller to this Linux wireless interface,
  which it drives over nl80211, such as a radio of `mac80211_hwsim`.
- `-S FILE`: save the last frame to a BMP file on quitting.
- `-l`: start with the colors as in sunlight.
- `-i FILE`: install a `.pbw` app and launch it; repeat for more.

(native-third-party-apps)=

## Third-party apps

The simulator interprets the ARM code of `.pbw` apps and their workers with
[Samsa](https://github.com/coredevices/samsa), a Thumb-2 interpreter, so they
install and run as on a watch. Install them from the command line, or as a
phone would, with the `pebble` tool and its phone simulator talking to the
console:

```shell
pbl run -- -i app.pbw
pebble install --qemu localhost:12344 --qemu-console localhost:12345 --pypkjs --platform emery app.pbw
```

In a browser, the page installs a `.pbw` dropped on it, picked with **Open
.pbw…**, or downloaded from a URL, also given as `?pbw=` in the page's
address. The host of that URL has to allow other origins.

Apps call the firmware through the SDK's jump table, using the 32-bit ARM
calling convention, while the firmware is a host program, often a 64-bit one. A thunk
per SDK function, generated from the SDK's `pebble.h` by
`pebble/tools/samsa/generate_thunks.py`, converts each call: pointers into the
app's RAM are mapped to the host, firmware objects outside it are handed to
the app as handles, structures whose layout differs are converted field by
field, and function pointers become host trampolines that call back into
the app. Variadic functions are converted by hand in `pebble/apps/normal/samsa`. The
firmware asks the process runtime (`pebble/process_management/process_runtime.h`)
for a process's addresses, its SDK table and how to run it, and Samsa
provides one in which processes not built into the firmware are
interpreted.

Some apps read firmware structures the SDK keeps opaque, through copies of
the watch firmware's definitions. Samsa shows them `GBitmap` and the SDK 2
animations as a watch lays them out; other such structures, such as
`Layer`, they see as the host lays them out, and misbehave.

An app that faults, passes a bad pointer or calls an SDK function there is
no thunk for is killed, as on a watch.

## Debugging

A fatal error aborts the process, so a debugger stops right there:

```shell
lldb build/pebbleos
gdb build/pebbleos
```

## Sanitizers

The compiler's sanitizers can be built in with Kconfig options:

```shell
pbl configure --board=native -DCONFIG_ASAN=y -DCONFIG_UBSAN=y pebble/apps/normal
```

- `CONFIG_ASAN`: AddressSanitizer, out-of-bounds and use-after-free accesses.
  The firmware heaps keep what they have not handed out poisoned.
  `CONFIG_ASAN_RECOVER` reports errors and goes on, with
  `ASAN_OPTIONS=halt_on_error=0`.
- `CONFIG_UBSAN`: UndefinedBehaviorSanitizer, without the alignment check.
- `CONFIG_TSAN`: ThreadSanitizer, not together with AddressSanitizer. Firmware
  threads take turns on one CPU, so it mostly checks the host side.

## In a browser

The `wasm` variant of the native board builds the same virtual watch as
WebAssembly, with [Emscripten](https://emscripten.org):

```shell
pbl configure --board=native/wasm pebble/apps/normal
pbl build
pbl run
```

{doc}`../../pbl/run` serves the build directory and opens
<http://localhost:8000/pebbleos.html> in a browser. The watch has the emulator's
frame: click its buttons, or use the arrow keys (left is back, right is
select); on touch platforms the mouse is a finger on the screen. The
firmware log is a click away. The Sunlight button, `L` or `?sunlight` in the
page's address show the colors as in sunlight. The flash lives in memory, so the watch starts
afresh on every load, and there is no shell. The {doc}`/playground` embeds
these builds in the documentation, one per platform in
`pbl_playground_platforms` in `docs/conf.py`.

Another page can embed a build in a frame and be its phone:

- `?screen` shows the screen alone, filling the frame, with no frame artwork,
  buttons or controls, and takes no input.
- `?serial` gives the parent page the console and the QEMU serial protocol,
  as `-c` and `-p` do on the command line. The frame posts
  `{pblReady: true, console: true}`, then the console's bytes as
  `{pblConsole: Uint8Array}` and the QEMU serial protocol's as
  `{pblSerial: Uint8Array}`; the parent posts its bytes back the same way,
  and a `.pbw` to install as `{pblInstall: Uint8Array}`. The parent is the
  phone once it opens a Pebble protocol session on the console, in the
  {doc}`console transport's frames </subsystems/pp/transports>`.

## How it works

The kernel's `posix` architecture (`kernel/arch/posix`) runs each kernel
thread as a pthread. Only the thread holding the CPU lock runs, and switches
hand the lock over explicitly, so scheduling stays the kernel's.

Interrupts come from host threads: the 1 kHz tick, the window's input and the
terminal. A
host thread takes the CPU lock between kernel threads, runs the handler as an
ISR and releases it, much like an interrupt arriving between instructions.
Kernel threads are not preempted while they hold the CPU, so an interrupt
waits for the running thread to block.

Drivers come in two halves: the top half is
firmware code, and the bottom half (`*_bottom.c`, listed with
`pbl_host_sources()`) talks to the host and sees none of the firmware headers.
The `posix` SoC (`soc/native/posix`) owns the process `main()`, which knows
no driver: it starts the firmware on a thread of its own and runs the main
thread hooks and command line options that bottoms register (`posix_host.h`).
SDL is one such bottom (`soc/native/posix/sdl`), selected by the drivers that
use it: the display (`DISPLAY_SDL`), the buttons (`BUTTON_SDL`, the keyboard)
and the touchscreen (`TOUCH_SDL`, the mouse). It runs on the main thread, as
macOS requires.

A native build is linked without the firmware linker script
(`PBL_NO_LINKER_SCRIPT`, decided in `cmake/modules/linker.cmake`). Tables
gathered from many files, like the shell commands, are iterable sections
(`PBL_ITERABLE_SECTION()`): the host linker collects them on its own but
cannot sort them, so code that lists their entries in order sorts them
itself.

In a browser there is a single thread. The kernel's posix architecture then
runs kernel threads as Emscripten fibers (`ARCH_POSIX_FIBERS`, with Asyncify)
instead of pthreads, and the host's main loop is the browser's: each turn it
delivers the interrupts, runs the kernel until it idles, and hands the browser
back its thread. A kernel thread that never blocks gives the browser a turn
every 20 ms.

The page a WebAssembly build is served in belongs to the application, which
gives it with `pbl_emscripten_page(SHELL <file> FILES <files>...)`: an
Emscripten shell file and what it loads next to it. The firmware's is
`pebble/apps/normal/emscripten/shell.html`, drawing the watch of its platform from
`pebble/apps/normal/emscripten/frames/<platform>`. Without one, a build gets Emscripten's
default page: the display and the log. `pbl_emscripten_preload(<file> <path>)`
puts a file at a path of the page's file system: the firmware preloads its
system resource pack where the flash driver looks for it.

Things the linker script provides on the target, such as the heaps, the app
RAM and the build ID, are plain objects in `soc/native/posix/memory.c`.
Firmware `malloc()` and `free()` are renamed to the firmware heaps at compile time, as
`--wrap` does on the target.
