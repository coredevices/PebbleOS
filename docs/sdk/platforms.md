# Platforms

A platform is what apps are built against. It is a name and a description:

| Part | Values |
| --- | --- |
| Display | width and height; rectangular or round; colour (8-bit) or black and white (1-bit) |
| Features | `microphone`, `smartstrap`, `smartstrap_power`, `health`, `compass`, `touch`, `rgb_backlight`, `speaker`, `barometer` |
| Limits | what an app may take: code and memory, worker memory, resources, the largest font glyph |
| ABI | what app binaries are compiled for, see [ABIs](#sdk-abis); `armv7m` is Cortex-M3 Thumb code with soft float |

The name labels the platform's directory in the SDK and in a `.pbw`.
Everything the builds need to know of a platform follows from its
description.

## Where platforms are defined

The platform is the firmware's: nothing below it (the kernel, the drivers,
a board) knows of it, and another application built on PebbleOS has none.
`pebble/Kconfig.platform` lists the platforms and declares what a platform
is described by. Each platform states its own values in
`pebble/platforms/Kconfig.<name>`. The firmware picks one for each board it
runs on, in its settings for the board, `pebble/boards/<board>.conf`:

```kconfig
CONFIG_PLATFORM_EMERY=y
```

Neither a board nor these settings can describe or alter a platform, so two
boards of one platform cannot differ. The frozen platforms (Aplite, Basalt,
Chalk and Diorite), whose SDK no longer changes, are described in
`pebble/tools/pebble_sdk_platform.py`. Their apps keep running on the
firmware the SDK was frozen with. Firmware may still be built for one, from a
`pebble/platforms/Kconfig.<name>` that describes it the same: its SDK stays
the frozen one.

## Adding a platform

Hardware that fits no platform gets one of its own: an entry in the choice
of `pebble/Kconfig.platform`,

```kconfig
config PLATFORM_SLATE
    bool "Slate"
```

and a `pebble/platforms/Kconfig.slate` with a default for each property it
has. What it leaves out keeps the default of `Kconfig.platform`: black and
white, rectangular, no feature, 64K for an app.

```kconfig
if PLATFORM_SLATE

config PLATFORM_NAME
    default "slate"

config PLATFORM_COLOR
    default y

config PLATFORM_DISPLAY_WIDTH
    default 240

config PLATFORM_DISPLAY_HEIGHT
    default 240

config PLATFORM_MICROPHONE
    default y

endif # PLATFORM_SLATE
```

The platform is added to `pebble/sdk/platforms.yml`, with the board its SDK is
built on ({doc}`building`).

The same file states the RAM of its apps, `APP_RAM_4X_SEGMENT_SIZE` and
`APP_RAM_4X_RUNTIME_SIZE`. The RAM of the 2.x and 3.x apps it runs follows
from its shape and colour depth.

No tool is told about the platform. `pebble/tools/pebble_sdk_platform.py` derives
from the description what the builds read:

- the defines apps are compiled with: `PBL_PLATFORM_SLATE`, `PBL_COLOR` or
  `PBL_BW`, `PBL_RECT` or `PBL_ROUND`, `PBL_DISPLAY_WIDTH` and `_HEIGHT`,
  one per feature, such as `PBL_MICROPHONE`, and `PBL_MODDABLE` if it
  runs Moddable apps;
- the tags of resource file names: `slate`, `color`, `rect`, `mic`, `240w`,
  `240h`;
- the size limits.

What the system draws differently per platform (the status bar, the action
bar, default text sizes) is known for Basalt, Emery, Flint and Gabbro. Any
other platform gets that of the nearest of Emery, Flint and Gabbro: Gabbro if
the display is round, Emery if it is rectangular and colour, Flint otherwise.

## In the SDK

`pbl build sdk` writes the description of the build's platform to
`build/sdk/<platform>/platform.json`:

```json
{
  "version": 1,
  "name": "emery",
  "abi": "armv7m",
  "display": { "width": 200, "height": 228, "shape": "rect", "color": true },
  "features": ["microphone", "smartstrap", "smartstrap_power", "health",
               "compass", "touch", "rgb_backlight", "speaker"],
  "limits": { "app_binary": 131072, "app_memory": 131072,
              "worker_memory": 10240, "resources": 1048576,
              "resources_appstore": 262144, "font_glyph": 512 },
  "moddable": true
}
```

The app build lists the platforms of an SDK from these files. The headers
and the library are shared by the platforms of an ABI ({doc}`building`), so a
platform is added to an SDK by adding a directory with this file and nothing
else. A project picks among them by
name, with `targetPlatforms` ({doc}`app_build`).

(sdk-abis)=

## ABIs

The ABI of a platform is what its app binaries are compiled for: the
instructions, how functions are called, and how a binary is moved to
where it is loaded. `ABIS` in `pebble/tools/pebble_sdk_platform.py` lists
them, and `ABI_BUILDS` there says what a binary of each is built with.

| ABI | Number | Compiled as | Toolchain |
| --- | --- | --- | --- |
| `armv7m` | 1 | Cortex-M3 Thumb, soft float, position independent, short enums | `arm-none-eabi` |
| `rv32imc` | none yet | RV32IMC, `ilp32` calls, soft float, position independent, short enums | `riscv64-pebbleos-elf`, `riscv64-unknown-elf` or `riscv-none-elf` |

Every platform is of the first ABI. `rv32imc` is **experimental**: no
watch runs it, only the emulator's RISC-V core, which is there to test it
({doc}`../boards/qemu_pebble/index`). What such a binary is compiled with
may still change, and with it every binary built before. A project is
only built for it when it asks (`PEBBLE_ABIS`, {doc}`app_build`), and
nothing serves those binaries to a watch.

An ABI is named after the instructions its binaries are made of and, where
there is a choice, how they call: never after a chip, which is one of
many that run them.

A binary and a watch say their ABI by its number. An ABI is given one
when it is no longer experimental, and then keeps it and what it stands
for: one that turns out wrong is replaced by another, with a name and a
number of its own. Until then its binaries say 255, which only firmware
made to test it runs, and a bundle tells them apart by name.

A binary says its ABI in its platform info, and a
watch refuses one of another ABI before it runs it. A binary without
a platform info is older than any ABI but the first, or built for a
frozen platform, and is `armv7m`. One that says it has a platform info
the watch cannot read, of a version it does not know or cut short, is
refused as well: what it is compiled for is in there.

### Why `rv32imc`

An app binary is built once and has to run on every watch of its ABI, so
the ABI is what all of them have, not what the best of them has:

- **M and C, not A:** every core we would put in a watch multiplies and
  runs compressed instructions. Atomics are missing from the smallest,
  and an app has no use for them: it has one thread and calls the
  firmware for anything shared.
- **Soft float:** a binary compiled for the F registers (`ilp32f`) does
  not start on a core without them, and many have none. A core that has
  them runs soft float as it is;
  the reverse cannot be had. Apps are also not where floats are worth
  their registers: the SDK's API is integer and fixed point but for
  `difftime()`,
  an app that draws and waits spends its time in the firmware, which is
  built for its own chip, floats included, and the calling convention
  cannot be changed for one app. It is the choice `armv7m` made, for the
  same reasons, on chips that mostly do have an FPU.
- **No bit manipulation or other extensions:** the same argument, with
  less to gain.
- **Short enums:** an enum takes the bytes its values need, which is what
  the ARM EABI does and RISC-V toolchains do not by default
  (`-fshort-enums`). Structures of the SDK hold enums, so an app and the
  firmware have to agree, and one layout for every ABI keeps them the
  same on all watches.

An ABI for cores with more can be added beside this one when a watch has
such a core and apps that need it; a watch can run both.

The table also says which of an ABI's flags the firmware that runs its
binaries has to be compiled with too (`firmware_flags`), and which it
must not be (`firmware_refused`): the two have to
agree on how a call is made and how a structure is laid out. The firmware
build is checked against them, and against the instructions of the ABI,
when it makes `libpebble.a`, so the firmware's own flags
(`cmake/modules/compiler.cmake`) cannot drift away from what apps are
built with. The check reads the flags of the build as a whole, not what a
single target adds to them.

An ABI that several toolchains build for takes the one installed next to
the SDK, or else the first of them on `PATH`. What a binary is compiled
with does not depend on which: the build names the libraries of `rv32imc`
by how the toolchains spell them (`rv32imc_zicsr_zifencei`), and gives
`time_t` its width itself.

With soft float, floating point arithmetic and 64-bit division are calls
into the compiler's own library, `libgcc`, which is linked into the app
and so has to be position independent too. That of each of these
toolchains is, `riscv64-pebbleos-elf` since SDK 0.1.21.

A binary of any ABI has the same header and is loaded the same way
({doc}`how_it_works`). What differs is

- the trampolines of `libpebble.a`, which reach the firmware's table of
  functions with the instructions of the ABI and leave the arguments of
  the call where the ABI passes them
  (`pebble/tools/generate_native_sdk/generate_app_shim.py`);
- which relocations name a word that holds an address, which the watch
  adds the load address to. For an ABI other than the first the build
  also knows which relocations need nothing done, and refuses a binary
  with any other: an address in an instruction, which the watch could not
  move, as in a library that was not compiled position independent.
  A word is left alone when it names a weak symbol nothing defines, which
  stays null, or a value that is no address. The build fails for a word
  outside of what is loaded.

### Testing an ABI no watch runs

No watch runs `rv32imc`, so its binaries are run on the host, by
`pebble/tests/sdk/`, and on the emulator:

```
pbl sdk 0.0.0 --platform emery --abi rv32imc
python -m pytest pebble/tests/sdk --sdk build-sdk/sdk-core/pebble \
    --api build-sdk/emery/pebble/pebble_api.json
```

The tests build the projects in `fixtures/` with the SDK, for both ABIs,
as a developer would: an app, an app with a worker, a package and an app
that uses it, and an app that needs the compiler's library. They check the
bundle and what each binary says of itself, and then run the `rv32imc`
binaries in `rv32run`, a small emulator of RV32IMC. It loads a binary with
the loader the firmware uses (`subsys/loader`), gives it a table of
functions that only take note of being called, and runs its code from the
entry point. A test then says which functions the app has to call, in
which order and with which arguments: a pointer out of the data has to
point where the app was loaded, a 64-bit `time_t` has to arrive whole. An
instruction that is not of the ABI, or a read or write outside the app,
its stack and what a function returned, ends the run.

That checks what is the same on any firmware: the trampolines, how
arguments are passed, the entry point and the relocations.

The firmware itself is checked on the emulator, whose `rv32` core runs
`rv32imc` apps: built for RISC-V, the firmware makes the `libpebble.a` of
that ABI (`CONFIG_PLATFORM_ABI`) and says the ABI's number, 255 while it
is experimental. An integration test has a phone send it an app out of a
bundle, the binary of its ABI and then the one of another, and expects
the first to run and the second to be refused
({doc}`../development/tests/integration`). The kernel has no user mode on
RISC-V yet, so an app runs there with the firmware's privileges: enough
to test an ABI, and one more reason no watch runs it:

```
cmake -S pebble/tests/sdk/fixtures/app -B build-app -G Ninja -DPEBBLE_ABIS=rv32imc
cmake --build build-app
pbl -b build-rv32 configure --board qemu_pebble/rv32 -DCONFIG_NIMBLE_HCI_DRIVER=y pebble/apps/normal
pbl -b build-rv32 build qemu_image_micro qemu_image_spi
pbl -b build-rv32 itest --no-build --bt-hci virtual --app-bundle "$PWD/build-app/app.pbb" \
    pebble/tests/integration/bluetooth/test_app_install.py
```

with `PEBBLE_SDK` naming the SDK built above for the first two commands.
The same test runs on the Cortex-M cores, with the binary of the first
ABI.

Only a flexible binary is built for another ABI than the first: a binary
built for a platform is for watches that all have the first. It is named
after the binary it is compiled from and its ABI, `any.rv32imc`, and has
the same resources.

## Flexible binaries

A binary built for a platform is right for one display, and a watch with
another display shows it in a bezel. A flexible binary is built for a
*class* of displays instead and is meant for every watch of that class. The
class a project gets unless it says otherwise is `any`, every display of
the ABI. A project may narrow it down to a shape, a colour depth or both,
as in `rect-any`, `any-color` and `rect-color`. `flexible_build()` in
`pebble/tools/pebble_sdk_platform.py` says what a binary is compiled with:

- `PBL_FLEXIBLE`.
- For a class of one shape `PBL_RECT` or `PBL_ROUND`, and for one of one
  colour depth `PBL_COLOR` or `PBL_BW`. What goes by them is then the
  constant it is in any build: `PBL_IF_ROUND_ELSE` by the shape,
  `PBL_IF_COLOR_ELSE` and `COLOR_FALLBACK` by the colour depth. A class of
  both asks the watch (below). `PBL_PLATFORM_TYPE_CURRENT` is a constant where
  the shape and the colour depth are known or the shape is round, and so
  not in `rect-any`. What goes by it, `ACTION_BAR_WIDTH` and
  `STATUS_BAR_LAYER_HEIGHT`, is a constant expression where both are known.
- No `PBL_DISPLAY_WIDTH` and `PBL_DISPLAY_HEIGHT`, so a size written into
  the source does not compile. The app lays out from the bounds of its
  window.
- No `PBL_PLATFORM_<NAME>`. `PBL_PLATFORM_TYPE_CURRENT` is the platform
  the class is most like.

- No feature define, as watches of a class differ in their features. The
  app asks the watch it runs on with `platform_has_feature()`, and
  `PBL_IF_MICROPHONE_ELSE` and `PBL_IF_HEALTH_ELSE` do so too: both of
  their arguments are compiled, and they are no longer constants.
  `PBL_IF_SMARTSTRAP_ELSE` stays the constant it is without the define.
- The define of each feature the binary *requires*. Such a binary is only
  for watches that have the feature, so there it is the constant it is in a
  build for a platform.

`platform_has_feature()` is answered by the firmware from its platform's
description, without a system call. It is part of the SDK since revision
116, in every build.

A class of the shape `any` (`any`, `any-color`, `any-bw`) is one binary for
both shapes. It is given `PBL_ANY_SHAPE` in place of `PBL_RECT` or `PBL_ROUND`
and asks the watch with `platform_display_is_round()`:
`PBL_IF_ROUND_ELSE` and `PBL_IF_RECT_ELSE` do. `PBL_PLATFORM_TYPE_CURRENT`
is `platform_get_type()`, the platform the system draws the app as, and
`PBL_PLATFORM_SWITCH` reads its platform once, so what goes by it
(`ACTION_BAR_WIDTH`, `STATUS_BAR_LAYER_HEIGHT`) asks once for each use. None of them is a constant in such a binary.
Its record and its manifest have the shape `any` (2 in the record), which
only a flexible binary has.

Code that goes by `PBL_RECT` or `PBL_ROUND` in the preprocessor would be
for neither shape in such a binary, and by `PBL_COLOR` or `PBL_BW` for
neither colour depth in one of the colour depth `any`. `pebble.h` ends by
refusing those names (`#pragma GCC poison`), so such code is an error
there and not a wrong drawing on the watch. It compiles as before in a
class that has the shape, or the colour depth.

A class of the colour depth `any` (`any`, `rect-any`, `round-any`) is one
binary for colour and black and white displays. It is given `PBL_ANY_COLOR` in place of `PBL_COLOR` or `PBL_BW` and asks
the watch with `platform_display_is_color()`: `PBL_IF_COLOR_ELSE`,
`PBL_IF_BW_ELSE` and `COLOR_FALLBACK` do, and are no constants in it. Its
manifest has the colour `any` and its record a colour depth of 0, which
only a flexible binary has.

A black and white display does not draw an image of more than four
colours, and a project may have a file for each shape, so such a binary
does not have one set of resources. Its default resource pack is the one
of the rectangular, black and white build of its class, which every
display shows. It has {ref}`resource packs <resource-packs>` for round
displays and for colour displays, each made as those of the build for that
shape and colour depth are: from the files tagged `~round` or `~color`,
and with images in colour. The code is the same for all, so what it makes
for itself has to go by the watch: a bitmap of `GBitmapFormat8Bit` cannot
be created on a black and white display.

A flexible build has a name, its class and the resource tags of the
features it requires joined by `+`: `rect-color`, `rect-color+mic`. The
builds look it up by that name like a platform, and it is the binary's
directory in the pbw. It is given 64K for its code and heap, which every
platform gives, unless its project asks for more; its other limits are the
smallest any platform of its class in the SDK has. {doc}`app_build` says how
a project asks for flexible binaries.

## What an app binary says

An app binary says what the platform it was built for is like, in a 16-byte
`PebblePlatformInfo` that follows the GNU build ID note. Neither the
`PebbleProcessInfo` header nor the note moves, so firmware that predates the
record finds both where they were. `PROCESS_INFO_HAS_PLATFORM_INFO` in the
header's flags says the record is there.

| Offset | Size | Field |
| --- | --- | --- |
| 0xA8 | 1 | version (1) |
| 0xA9 | 1 | length of the record in bytes (16) |
| 0xAA | 1 | ABI, by its number ([ABIs](#sdk-abis)) |
| 0xAB | 1 | display shape: 0 rectangular, 1 round, 2 either (flexible binaries only) |
| 0xAC | 2 | display width |
| 0xAE | 2 | display height |
| 0xB0 | 4 | features, one bit each in the order of the list above |
| 0xB4 | 2 | app memory the binary needs, in KiB |
| 0xB6 | 1 | bits of colour of a pixel: 1 for black and white, 6 for 64 colours, 0 for either (flexible binaries only) |
| 0xB7 | 1 | flags: bit 0 is set in a flexible binary, bit 1 in one with a set of resource packs |

Fields are only added at the end and the length grows with them, so a reader
skips what it does not know. It also ignores the feature bits it does not
know, and takes a display shape it does not know as one it cannot show.

The display width and height of a flexible binary are the largest it draws
to, zero for any, and it has the app memory it asks for. A rectangular
display larger than that gives it a framebuffer of that size and shows it
as it does an app built for a smaller display; a round one cannot, and
gives it its own. Its features are those it *requires*: the firmware does
not launch it on a watch that lacks one of them and tells the user so, and
gives it a framebuffer of the display's size. The features of any other binary say what its platform
has and are not held against the watch. Firmware that predates the flag
cannot read a record without a display size and takes the binary to be for
its own platform.

A binary with bit 1 set works with any of several resource packs
({ref}`below <resource-packs>`). The `resource_timestamp` of its
`PebbleProcessInfo` is then the ID of the set, and the firmware launches it
with resources whose manifest has that ID for a timestamp, where it
otherwise asks for the pack whose CRC is the header's `resource_crc`. The ID
is never zero, which is the timestamp of a pack of no set.

A platform that `PebbleProcessInfoFlags` has no value for, and every
flexible binary, is
`PROCESS_INFO_PLATFORM_OTHER` there. Firmware that predates the record takes
such an app to be for its own platform. Apps for the frozen platforms carry
no record: the firmware knows those platforms, and their SDK does not know
the record.

## What a pbw says

The `manifest.json` of each binary's directory in a pbw describes the
platform the binary was built for, so whoever installs the pbw can match a
binary to a watch without knowing the platform's name:

```json
"platform": {
  "version": 1,
  "name": "flint",
  "abi": "armv7m",
  "display": { "width": 144, "height": 168, "shape": "rect", "color": false },
  "features": ["microphone", "health", "compass", "speaker", "barometer"],
  "limits": { "app_memory": 65536 }
}
```

It is the part of `platform.json` a binary is matched by. A directory whose
manifest has no `platform` is of the platform it is named after.

A flexible binary has no display size, at most the largest it draws to,
and lists the features it requires in place of those of a platform:

```json
"platform": {
  "version": 1,
  "name": "rect-color+mic",
  "abi": "armv7m",
  "flexible": true,
  "display": { "shape": "rect", "color": true, "maxWidth": 512, "maxHeight": 512 },
  "requires": ["microphone"],
  "limits": { "app_memory": 65536 }
}
```

A reader that predates flexible binaries cannot read a display without a
size, and passes the directory over.

(resource-packs)=
### Resource packs

An image drawn for a small display is not right on a large one. A flexible
binary may come with several resource packs, each for displays of at least
a size, and whatever installs the pbw sends the one for the watch. They sit
beside the default pack and the manifest lists them:

```json
"resources": { "name": "app_resources.pbpack", "size": 4252, "crc": 2913461832, "timestamp": 1779213600 },
"resourcePacks": [
  { "name": "app_resources~144w.pbpack", "minWidth": 144, "minHeight": 0, "size": 4253, "crc": 626061606 },
  { "name": "app_resources~200w.pbpack", "minWidth": 200, "minHeight": 0, "size": 4254, "crc": 295332425 }
]
```

- Every pack has the same resources under the same IDs. They differ in
  which file of the project each resource was made from.
- The pack to send is the one with the largest `minWidth`, and of those the
  largest `minHeight`, among the packs whose minimums the watch's display
  meets. If none does, or the installer knows nothing of packs, it is the
  default pack under `resources`, which is for the smallest displays.
- A pack with `"color": true` is for colour displays only, and one with
  `"shape": "round"` for round displays only. A binary built for both
  colour depths or both shapes has them:
  `{ "name": "app_resources~round~color.pbpack", "minWidth": 0, "minHeight": 0, "shape": "round", "color": true, ... }`.
  Of the packs a display may take, it gets one for its shape before one for
  every shape, then one for colour displays before one for every colour
  depth, and then the largest by the minimums. An installer skips a pack
  with a mark it does not know. Where the pack for a kind of display and
  size would be no other than what such a display gets without it, there is
  none.
- All packs of a binary carry the ID of their set, so the binary launches
  with any of them and with no pack of another build.

## What a watch says

A watch says what its own platform is like in its answer to the version
request (Pebble protocol endpoint `0x0010`), so a phone or tool can pick a
binary for a platform it has never heard of. The description follows
everything the answer held before, 155 bytes in, and capability bit 30 of
the same answer says it is there. Readers that do not know it ignore the
extra bytes.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | version (1) |
| 1 | 1 | length of the description in bytes (32) |
| 2 | 1 | ABI |
| 3 | 1 | display shape |
| 4 | 2 | display width |
| 6 | 2 | display height |
| 8 | 4 | features |
| 12 | 2 | app memory the watch gives an app, in KiB |
| 14 | 1 | bits of colour of a pixel |
| 15 | 1 | reserved, zero |
| 16 | 16 | name of the platform, padded with zeros |

The fields before the name are those of `PebblePlatformInfo`, with the same
values, but big endian like the rest of the answer. Here too fields are only
added at the end, and the length grows with them. A watch whose answer has
no description is of the platform its hardware revision stands for.

## Apps built for a smaller display

A watch runs an app built for a display of its own shape that is no larger
than its own in either direction. The app draws to a framebuffer of the size
it was built for, taken from its `PebblePlatformInfo`, or from its platform
when the binary carries none, and the compositor shows it either

- centered in a black bezel, the only way on black and white displays, or
- scaled up as far as its aspect ratio allows, with black bars beside it or
  above and below it.

On boards with `CONFIG_APP_SCALING` the user picks between the two in the
display settings. An app is not stretched, with one exception that
predates this: on Emery and Gabbro a scaled app of a legacy size (144x168,
or 180x180 on Gabbro) fills the display, as it always has. No other
platform does that. A round display only shows the sizes that have a row
table: its own and 180x180.

## The app bundle

A flexible project builds an app bundle, `<project>.pbb`, not a pbw. It is
a zip of the same directories a pbw has, one per binary with its manifest,
resources and resource packs, beside `appinfo.json` and the JS, and a
`bundle.json` at its root that lists them:

```json
{
  "formatVersion": 1,
  "binaries": [
    {
      "directory": "any",
      "platform": { "name": "any", "flexible": true, "display": { "shape": "any", "color": "any", "maxWidth": 512, "maxHeight": 512 }, "requires": [], "limits": { "app_memory": 65536 } },
      "resources": "app_resources.pbpack",
      "resourcePacks": [
        { "name": "app_resources~200w.pbpack", "minWidth": 200, "minHeight": 0 }
      ]
    },
    { "directory": "basalt", "platform": { "name": "basalt" }, "resources": "app_resources.pbpack" }
  ]
}
```

`platform` is that of the directory's manifest, and a pack says what display
it is for as it does there. A binary with a worker has `"worker": true`.

A flexible binary compiled for another ABI ([ABIs](#sdk-abis)) has a directory
of its own, `any.rv32imc`, with the binary and its manifest and no
resources: they are those of the binary it is compiled from. Its entry
lists them as that one's does, and says where they are with
`"resourcesDirectory": "any"`. Its manifest says the same, and has no
`resources` of its own. A reader skips a binary of an ABI it does not
know, as one that fits no watch it serves.

A bundle is not installed as it is. Whatever has the bundle and knows the
watch, the app store or `pebble-tool`, picks the binary and the resource
pack for it by the rule below and makes a pbw of them, which is what the
phone app is given. So the rule is applied where the bundle is, and what
installs a pbw needs to know neither flexible binaries nor resource packs.
The native simulator takes a bundle as it takes a pbw.

A reader refuses a `formatVersion` it does not know.

## Which binary a watch runs

Whatever makes the pbw for a watch out of an app bundle, or installs a pbw
with more than one binary, picks one of the binaries for the watch. It
compares what the watch says of its platform with what each directory's
manifest says, by one rule.

A binary **fits** a watch when

- it is of the watch's ABI,
- its display has the watch's shape, or it is a flexible binary built for
  both shapes, and is no larger in either direction,
- it has no colour if the watch has none, or is a flexible binary built
  for both colour depths, and
- it needs no more app memory than the watch gives.

A flexible binary has no display size to compare. A display larger than
the `maxWidth` or `maxHeight` it may have shows it in a part of itself,
which a round one cannot: that one it does not fit. It fits when the watch
also has every feature it requires, and a feature the installer has not
heard of is one the watch lacks. The features of a binary built for a
platform are not part of the rule: the firmware answers for hardware that
is missing. Among the binaries that fit, the best is, in this order,

1. that of the watch's own platform,
2. one for the very display of the watch,
3. a flexible one of the watch's colour depth, then a flexible one built
   for both colour depths, and of several the one that requires the most
   features,
4. one for the largest display, where a flexible binary counts as one for
   as much of the watch's display as it draws to,
5. a flexible one built for the watch's shape before one built for both,
6. one of the watch's colour depth,
7. that of the newest platform, where a platform the installer has not
   heard of is newer than those it has, and
8. the first by name.

Watches of the frozen platforms are not asked: they take the directories
they always took.

`pebble/tools/tests/platform_fit_cases.json` is a table of watches, binaries and
the order they come out in, which every implementation of the rule is held
to. `pebble/tools/platform_fit.py` is one, there to check the table. The native
simulator, which installs a pbw itself, goes by directory names: after the
binary of its own platform it takes a flexible one whose name lists only
features it has, then the binaries of other platforms in the order above.
