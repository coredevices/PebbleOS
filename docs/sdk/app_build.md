# Building apps

Apps, watchfaces and Pebble packages build with CMake. The SDK ships a
CMake package, `PebbleSDK`, that a project finds before `project()`.
Building with `waf` still works but is deprecated: it warns on every
build, and will be removed.

## A project

A project is two files: `package.json` says what the app is (name, UUID,
target platforms, resources, message keys, capabilities, dependencies),
and `CMakeLists.txt` says what it is built from.

```cmake
cmake_minimum_required(VERSION 3.20)

# Before project(): the SDK selects the toolchain.
find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})

project(my-watchface C)

pebble_app(SOURCES src/c/main.c src/c/weather.c)
pebble_js(SOURCES src/pkjs/index.js)
```

`pebble build` builds it. Without the `pebble` tool, point CMake at the
SDK, the directory holding its `cmake/`, `common/` and platform
directories:

```shell
export PEBBLE_SDK=/path/to/pebble-sdk
cmake -B build -G Ninja
cmake --build build
```

The build writes `build/<project directory>.pbw`, or the app bundle
`build/<project directory>.pbb` of a flexible project, and for each platform
`build/<platform>/pebble-app.elf`, where `pebble` looks for symbols.

Compile commands for editors are CMake's to write: configure with
`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` (`pebble build --
-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) for `build/compile_commands.json`.

## How it works

`find_package(PebbleSDK)` reads `package.json` once, at configure time:
it validates it, numbers the message keys, picks each resource's file for
each platform (`image~color.png` over `image.png`), unpacks the Pebble
packages the project depends on, and writes what does not depend on the
code (`appinfo.json`, the per-platform `appinfo.auto.c`, the message key
sources, the linker scripts). Changing `package.json`, adding a file to
`resources/` or installing a package reconfigures the project.

A project builds for the platforms its `targetPlatforms` lists, out of
those the SDK has, and for all of them without the list. An entry names a
platform, or the capabilities a platform has to have, written as the tags
resource file names use and joined by `~`:

```json
"targetPlatforms": ["emery", "round", "bw~mic"]
```

That is Emery, every round platform, and every black and white platform
with a microphone. A resource's own `targetPlatforms` reads the same way.
The built `appinfo.json` lists platforms by name. The deprecated waf build
only takes names.

A project that is not flexible is built for fixed displays. When the SDK has
a platform it does not fill, one that would show a binary of a smaller
display in a bezel or has no binary at all, configuring the project says so
in a note.

### Flexible projects

A project with `"flexible": true` in the `pebble` object of its
`package.json` builds flexible binaries ({doc}`platforms`): by default one,
which runs natively on every watch.

```json
"flexible": true,
"targetPlatforms": ["color~rect~mic", "round", "basalt"],
"appMemory": 131072,
"maxDisplay": { "width": 400, "height": 240 }
```

- Without `targetPlatforms` it builds `any`, one binary for every display,
  which asks the watch for its shape and colour depth when it runs.
- An entry narrows that down: `rect` or `round` to a shape, `color` or `bw`
  to a colour depth. The binary is then built for it and no longer asks.
  A feature in an entry is one the binary requires: it is a constant in
  that binary again, and the binary is only for watches that have it. Here
  that is `rect-color+mic` and `round-any`.
- An entry of `any` is the binary for every display beside narrower ones,
  and `mic` alone is `any+mic`.
- An entry that names a platform builds a binary for that display, which a
  watch of the platform prefers. No platform is built for unless named.
- `appMemory` is what the flexible binaries get for their code and heap, in
  bytes, in place of 64K. They then only fit watches that give that much.
- `maxDisplay` is the largest display the flexible binaries draw to, in
  place of 512 by 512; 0 for a side is no limit. A larger display shows the
  app in a part of itself, as it does one built for a smaller display.

A resource file with a size tag (`icon~200w.png`) is for displays at least
that large in a flexible project. Each flexible binary gets a resource pack
per such size beside its default one, in `<build>/<name>/packs/`, and the
app bundle carries them all.

A flexible project builds an app bundle, `.pbb`, in place of a pbw. It holds
every binary of the project with its resource packs, and is not installed as
it is: the app store, or `pebble-tool` for a watch at hand, makes the pbw for
a watch out of it, with the binary and the resources that watch takes
({doc}`platforms`). A pbw is thus always something any installer can
install, and a tool that does not know flexible binaries is never handed
one.

A Pebble package can be flexible too, and then ships a library for each
class. Unlike an app it is still built for the platforms its entries are
for, so that an app built for a platform can use it. A flexible app needs that of each package
it uses: its binary of a class links the package's library of that class,
and one that requires features takes the library that requires the most of
them when the package has none for all of them, which configuring the project
notes. That library asks the watch for a feature where it uses
`PBL_IF_<FEATURE>_ELSE` or `platform_has_feature()`. What it decides with
`#ifdef PBL_MICROPHONE` was decided without the feature: a package that does
so has to be built for the features too, with an entry such as
`"color~rect~mic"` in its own `targetPlatforms`.

The source of a flexible project has no display size to go by and asks for
features when it runs; `pebble doctor` finds what stands in the way, and
{doc}`flexible_apps` goes through what to change. The
deprecated waf build does not build flexible projects.

One build directory builds every platform the project targets. The code is
described once, on an interface target, and built once per platform with
that platform's `pebble.h` and flags:

```{mermaid}
flowchart LR
  app["app (interface)"] --> app_basalt & app_emery & app_gabbro
  pj["package.json"] --> res_basalt & res_emery & res_gabbro
  res_basalt["basalt resources"] --> app_basalt
  res_emery["emery resources"] --> app_emery
  res_gabbro["gabbro resources"] --> app_gabbro
  app_basalt & app_emery & app_gabbro --> pbw["my-watchface.pbw"]
  js["PebbleKit JS"] --> pbw
```

Settings for all platforms go on the interface, those for one platform on
its target:

```cmake
target_compile_definitions(app INTERFACE SHOW_SECONDS=1)
target_include_directories(app INTERFACE src/c)
target_compile_options(app_aplite PRIVATE -DSMALL_FONTS)
```

Platform differences in the code itself use the `PBL_*` defines, as
before.

A build compiles for one ABI ({doc}`platforms`). For each other one a
flexible project is built for, it configures and runs a build of the same
project in `<build>/abi/<ABI>`, with that ABI's toolchain. That one builds
the flexible binaries alone, as `app_any.rv32imc`, and the first puts them
into the bundle, or into `dist.zip` for a package. What the project's
`CMakeLists.txt` sets reaches both builds, and so do the settings of the
first (its cache): the project's own and, of CMake's, how to compile and
where to look: the build type, the C standard, the compiler and linker
flags and the search paths (`CMAKE_BUILD_TYPE`, `CMAKE_C_STANDARD`,
`CMAKE_C_FLAGS`, `CMAKE_EXE_LINKER_FLAGS`, `CMAKE_PREFIX_PATH`,
`CMAKE_MODULE_PATH` and the like). The compiler and its tools, and
what says which build it is, do not. Nor does a path the first build
found (`find_path()`, `find_library()`), which the second looks for
itself, for its own ABI: a path reaches it when it is given with `-D`,
which the SDK tells from one that was found where
`find_package(PebbleSDK)` comes before the project's own settings, as it
does ahead of `project()`. A setting the first build no longer
has is removed from the second. The second runs on every build, and finds
out for itself what is out of date.

## Functions

`pebble_app(SOURCES ...)`
: The app. Creates the `app` interface and an `app_<platform>` executable
  for every platform. More sources can be added with
  `target_sources(app INTERFACE ...)`.

`pebble_worker(SOURCES ...)`
: The background worker, on `worker` and `worker_<platform>`.

`pebble_js(SOURCES ... [ENTRY file])`
: PebbleKit JS. With `enableMultiJS`, webpack bundles the sources into
  `pebble-js-app.js` starting from `ENTRY` (by default `main.pkjs` in
  `package.json`, else `src/pkjs/index.js`); without it, the files are
  copied into the pbw as they are, and one the project generates in the
  build directory is taken from there. In a package, the JS it ships.

`pebble_package(SOURCES ... HEADERS ...)`
: A Pebble package (`"projectType": "package"`): a `lib<name>.a` per
  platform on `package` and `package_<platform>`, packed with the headers,
  resources and JS into `dist.zip` next to `package.json`.

These are called from the top-level `CMakeLists.txt`.

## Options

`PEBBLE_PLATFORMS`
: Build for some of the project's `targetPlatforms` only, e.g.
  `-DPEBBLE_PLATFORMS=emery` while developing.

`CMAKE_BUILD_TYPE`
: `Release` (the default) builds with `-Os` and defines `RELEASE`;
  `Debug` builds with `-O0` and defines `PBL_DEBUG`. `pebble build --debug`
  selects `Debug`.

`PEBBLE_WARNINGS_AS_ERRORS`
: Fail on compiler warnings. Off by default.

`PEBBLE_ABIS`
: Also build a flexible project for these ABIs no firmware runs yet
  ({doc}`platforms`), e.g. `-DPEBBLE_ABIS=rv32imc`. The
  environment variable of the same name is the default. It needs the
  toolchain of each, next to the SDK or on `PATH`, and every Pebble package
  the project uses built for it.

`CMAKE_C_STANDARD`
: Apps build as C99 unless the project sets another standard before
  `find_package(PebbleSDK)`.

`PEBBLE_TIMESTAMP`, `SOURCE_DATE_EPOCH`
: The timestamp recorded in the binaries and the pbw, the configure time
  by default.

## Pebble packages

Packages come from `npm install`, as listed in the `dependencies` of
`package.json`. A Pebble package's `dist.zip` is unpacked into the build
directory, never into `node_modules`; its headers are on the include path,
its archive is linked, its resources join the app's and its message keys
are numbered with the app's. Packages are linked as a group, so their order
does not matter. Plain npm packages are only seen by webpack.

## Porting from waf

`pebble convert-project` ports a project: it writes a `CMakeLists.txt`
listing the C files and the JS the `wscript` builds, with the compiler
and linker flags it appends, and keeps the `wscript` as `wscript.backup`.
What else the `wscript` does it cannot translate; it lists those lines,
on the terminal and at the end of the `CMakeLists.txt`, to port by hand.

By hand, a project whose `wscript` is the SDK's default ports by adding a
`CMakeLists.txt` like the one above, listing the C files under `src/c/`
(and `worker_src/c/`) and the JS under `src/pkjs/` that the `wscript`
built, and deleting the `wscript`. Customised wscripts translate to plain
CMake:

| `wscript` | `CMakeLists.txt` |
| --- | --- |
| `ant_glob('src/**/*.c')` | the sources, listed: `pebble_app(SOURCES src/main.c ...)` |
| `ant_glob(..., excl=['src/c/x.c'])` | the sources, without `src/c/x.c` |
| `ctx.env.append_value('CFLAGS', [...])` | `target_compile_options(app INTERFACE ...)` |
| `ctx.env.append_value('DEFINES', 'X=1')` | `target_compile_definitions(app INTERFACE X=1)` |
| `ctx.env.append_value('LINKFLAGS', [...])` | `target_link_options(app INTERFACE ...)` |
| `pbl_build(..., includes=[...])` | `target_include_directories(app INTERFACE ...)` |
| `pbl_bundle(js_entry_file='src/js/app.js')` | `pebble_js(SOURCES ... ENTRY src/js/app.js)` |
| a script run from `build()` that writes a resource | `add_custom_command(OUTPUT resources/... ...)`: the resource step waits for it |
| a file written from `build()` | `file(CONFIGURE ...)` or `add_custom_command()` |
| `pbl_suppress_newer_gcc_warnings()` | nothing: warnings are not errors unless asked for |

A watchface that builds part of its code as resources with a script of its
own, and its flags:

```cmake
set(blobs plan feast show)
list(TRANSFORM blobs REPLACE "(.+)" "${CMAKE_SOURCE_DIR}/resources/data/\\1_code.bin"
  OUTPUT_VARIABLE blob_outputs)
add_custom_command(
  OUTPUT ${blob_outputs}
  COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/build_blob.py --cc ${CMAKE_C_COMPILER}
  DEPENDS ${blob_sources}
  VERBATIM
)

pebble_app(SOURCES src/c/main.c)
target_compile_options(app INTERFACE -ffp-contract=off -flto)
target_link_options(app INTERFACE -flto -Os -Wl,-u,__pbl_app_info)
```

Projects still on `appinfo.json` move to `package.json` first, with
`pebble convert-project`.

### What changes

- An oversized `menuIcon` or `publishedMedia` image is a warning. waf
  compared the width and height as a pair, so it let most oversized images
  through and refused a few.
- A package whose resource has platform variants (`icon~color.png`)
  packages; waf failed to.
- `capabilities` in `appinfo.json` are sorted.
- Source maps name package JS by where it was unpacked, in the build
  directory.

Otherwise the pbw is the same: the projects used to test the port built to
the same binaries, resource packs and `appinfo.json` with both.
