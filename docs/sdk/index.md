# Application SDK

Watchfaces, watchapps and background workers are third-party programs,
built outside this repository against the application SDK. The SDK is the
contract between them and the firmware: the API apps can use, and the
binary interface through which they call it.

The SDK is generated from the firmware, by the same build:

- `pebble.h` and `pebble_worker.h` declare the API: the functions, types
  and constants of `pebble/apps/common/applib/` that are exported. One header serves
  every platform of an ABI.
- `libpebble.a` is what apps link against. It holds no implementation,
  only one small trampoline per exported function, which jumps into the
  firmware.
- The app project templates, the resource tools and the CMake package app
  developers build with ({doc}`app_build`) complete the distribution, along
  with the deprecated `waf` build.

App developers do not use these files directly: the
[`pebble` tool](https://github.com/coredevices/pebble-tool) downloads a
released SDK and builds apps with it.

## Platforms

An app is built once per platform it supports, and each build sees the
SDK for that platform: its display size, shape and color depth, and the
functions only some platforms have.

| Platform | Display | Watches |
| --- | --- | --- |
| Flint | 144 × 168, black and white | Pebble 2 Duo |
| Emery | 200 × 228, color | Pebble Time 2 |
| Gabbro | 260 × 260 round, color | Pebble Round 2 |

{doc}`platforms` describes what a platform is made of and how one is added.

## Versions and compatibility

Every app records the SDK version it was built with, a major and a minor
number, in its header. The firmware runs an app when the major matches its
own and the minor is not newer: apps built with an older SDK keep working
on newer firmware, while an app built with a newer SDK is refused, as it
may call functions the firmware does not have.

Each SDK version adds exported functions without moving the existing ones,
so new firmware stays compatible with every app built before it.
{doc}`exporting` describes how that is kept, and {doc}`how_it_works` how
an app's calls reach the firmware.

### 64-bit `time_t`

From SDK revision 121 (version 5.120), `time_t` is 64 bits wide in apps
built for emery, flint and gabbro, so they keep working past 2038. Apps
built before keep their 32-bit `time_t` and run unchanged, and so do
aplite, basalt, chalk and diorite builds, which stay 32 bits. Rebuilding
an app for one of the current platforms changes it in these ways:

- A `time_t`, or a structure holding one, that the app persists or sends
  changes size: `persist_write_data()` records, AppMessage and
  `DataLogging` payloads, and what the phone side reads from them. Read
  what an earlier build wrote at its old size, or write times as an
  explicit `int32_t` or `int64_t`. `persist_write_int()` keeps taking 32
  bits.
- `time_t` is a `long long`: `printf("%ld", time(NULL))`, also in
  `APP_LOG()` and `snprintf()`, gets a `-Wformat` warning, which fails
  the build where warnings are errors, and prints the wrong value. Use
  `%lld`, or cast to the type the format names.
- A package library is used at the SDK it was built with: one built with
  an older SDK keeps calling the 32-bit functions, so its `time_t` stays
  32 bits wide. Pass times to and from it accordingly, or rebuild it.
- Only `pebble.h` binds the plain names to the 64-bit functions. A source
  that declares one itself, such as `time_t time(time_t *);`, instead of
  including `pebble.h`, or a binding to the SDK written by hand in another
  language, calls the 32-bit function while its `time_t` is 64 bits.
  Include `pebble.h`, or bind to the symbol it names.

## Bluetooth LE accessories

From SDK revision 122 (version 5.121), apps and workers can connect to
Bluetooth Low Energy accessories themselves: {doc}`ble_central`.

```{toctree}
:hidden:

app_build.md
flexible_apps.md
platforms.md
how_it_works.md
exporting.md
building.md
recognizers.md
ble_central.md
```
