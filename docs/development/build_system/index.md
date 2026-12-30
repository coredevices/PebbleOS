# Build system

The firmware is built by these cooperating pieces:

- [Kconfig](kconfig.md) decides *what* is built: every option, driver and
  service is a symbol, and a board's defconfig plus the application's
  fragments resolve to one configuration per build directory.
- [Devicetree](devicetree.md) describes the board's hardware, for boards
  that have it: which drivers its devices enable, and their instances.
- [CMake](cmake.md), with Ninja as the generator, decides *how*: each
  directory declares a library from the sources its symbols enable, and all
  of them are linked into a single firmware image.
- Python generators under `tools/cmake/` produce what neither can express
  directly: the Kconfig output itself, resources, version and registry
  headers, and the post-link image steps.

{doc}`../../pbl/index` drives the whole thing, but adds nothing a plain
CMake invocation cannot do:

```shell
cmake -B build -GNinja -S pebble/apps/normal -DBOARD=asterix
cmake --build build
```

The firmware is three applications of PebbleOS, built from
`pebble/apps/normal`, `pebble/apps/prf` and `pebble/apps/mfg` as any other is
from its own directory; {doc}`applications` covers how.

## From configuration to image

```{mermaid}
flowchart TD
  in["BOARD, -DCONFIG_*"]
  kconfig["tools/cmake/kconfig.py"]
  cfg[".config, autoconf.h, config.cmake"]
  cmake["pebble/apps/normal/CMakeLists.txt, cmake/modules/<br/>third_party, lib, kernel, soc, subsys, drivers, pebble"]
  libs["Object and static libraries<br/>one pbl_library() per directory"]
  gen["Resource pack, generated headers<br/>pbl_resources() in pebble/cmake/, tools/cmake/ generators"]
  link["pbl_link_firmware()"]
  out["pebbleos.elf, .hex, .bin,<br/>log hash dictionary"]
  in --> kconfig --> cfg --> cmake
  cmake --> libs --> link
  cmake --> gen --> link
  link --> out

  classDef app fill:#fa4a36,stroke:#fa4a36,color:#ffffff
  classDef system fill:#fd8a7c,stroke:#fd8a7c,color:#171717
  classDef base fill:#525252,stroke:#525252,color:#ffffff
  class in,out app
  class kconfig,cmake,link system
  class cfg,libs,gen base
```

1. **Configure.** `find_package(PebbleOS)`, from the application's
   `CMakeLists.txt`, takes the board (`-DBOARD=`), and hands it with any `-DCONFIG_*`
   overrides to `tools/cmake/kconfig.py`. It writes `.config`,
   `autoconf.h` and `config.cmake`, which CMake includes, so every Kconfig
   symbol becomes a CMake variable.
2. **Toolchain.** The bare-metal ARM toolchain comes from the installed
   PebbleOS SDK; boards that do not run on ARM, such as `native`,
   bring their own `toolchain.cmake`, and so do cores of a board, such as
   the RISC-V `nrf54l15dk/cpuflpr`, with `toolchain.<core>.cmake`, here
   `cmake/toolchain/riscv.cmake`. An image without `CONFIG_XIP` is linked
   to run from RAM, and its hex to be stored in its flash partition, from
   where another core copies it, as the FLPR's is.
3. **Libraries.** PebbleOS's directories, then the firmware's, are added
   in turn. Each one
   contributes libraries, global include directories, linker script
   fragments and generated sources through the `pbl_*` helpers.
4. **Generated sources.** Version and registry headers, the resource
   pack and its tables, and the SDK syscall shims are produced by custom
   commands; every library waits for the generated headers.
5. **Link.** `pbl_link_firmware()` preprocesses the linker script with the
   registered fragments, links every library into `pebbleos.elf`, and
   derives the flashable images, the log hash dictionary and the size
   checks from it.

Kconfig re-runs whenever a Kconfig file or a configuration fragment
changes, and CMake regenerates whenever a `CMakeLists.txt` does, so
`pbl build` is all that is needed after editing either.

## Build directory

| Path | Contents |
| --- | --- |
| `.config` | The resolved configuration |
| `autoconf.h` | Every symbol as a C macro, force-included into each compilation |
| `config.cmake` | Every symbol as a CMake variable, plus the board name, revision and runners |
| `menuconfig.conf` | Changes made with {doc}`../../pbl/menuconfig`, kept across reconfigurations |
| `pebbleos.elf`, `.hex`, `.bin` | The firmware image |
| `system_resources.pbpack` | The system resource pack |
| `log.dict.json` | The dictionary that decodes hashed log messages, with `CONFIG_LOG_HASHED` |
| `generated/` | Generated headers and sources |
| `linker/` | The linker script fragments, collected per hook point |

## PebbleOS SDK

`cmake/modules/pebbleos_sdk.cmake` locates the installed SDK once and caches
it as `PEBBLEOS_SDK_ROOT`. It honours `PEBBLEOS_SDK_ROOT` from the
environment, which the SDK's `env.sh` exports, and otherwise picks the
newest `pebbleos-sdk-<version>` under the home directory or `/opt` that
satisfies `SDK_VERSION`. Pass `-DPEBBLEOS_SDK_ROOT=<dir>` when configuring
to use a specific one. `SDK_VERSION` is the oldest SDK the firmware builds
with: newer ones are accepted, and configuring fails with an SDK whose
directory name gives an older version, whichever way it was chosen. Every
tool lookup then uses the SDK as its first search path: the toolchain, and
`PBL_QEMU`, `PBL_QEMU_RISCV32` and `PBL_SFTOOL` for the `pbl` device
commands, which read them back from `CMakeCache.txt`. Each is an ordinary
`find_program` result, so it is cached too and can be overridden with
`-D`.

## Toolchain

The toolchain is named by the prefix of its tools, `CROSS_COMPILE`, as in
`/opt/arm/bin/arm-none-eabi-`. `cmake/modules/cross_compile.cmake` takes it
from `-DCROSS_COMPILE=<prefix>` or the environment, a prefix without a
directory being looked up on `PATH`. Otherwise it takes the first target
tuple whose `gcc` it finds, in the SDK, then on `PATH`: for Arm, the SDK's
`arm-pebbleos-eabi`, then `arm-none-eabi`, as Arm's own toolchain and the
distributions' packages name it; for RISC-V, the SDK's
`riscv64-pebbleos-elf`, then `riscv64-unknown-elf` and `riscv-none-elf`. An external toolchain needs no SDK, though
it has to provide picolibc or the build compiles picolibc from source.

The prefix is cached as a full path, with the tools CMake uses
(`CMAKE_OBJCOPY`, `CMAKE_NM`, `CMAKE_READELF`, `CMAKE_ADDR2LINE`, …) and
`PBL_GDB` for `pbl debug`. Build steps hand it to the scripts they run in
`CROSS_COMPILE`, so they run the same toolchain; `tools/cross_compile.py`
resolves the tools of a script from it, or, run on its own, from the first
of the same tuples on `PATH`. A native build that still needs the Arm
toolchain, to generate the app SDK, finds it the same way in
`PBL_ARM_CROSS_COMPILE`.

## Directory layout

```text
Kconfig.pebbleos      the configuration tree of PebbleOS, which the
                      application's Kconfig sources
boards/<board>/       defconfig, Kconfig, manifest and device definitions
                      (<board>.c) of each board
pebble/               the firmware: CMakeLists.txt, Kconfig, prj*.conf and
                      boards/, as any application
pebble/cmake/         the firmware's own modules: resources, bundle,
                      app SDK
cmake/modules/        the build model, split by concern; os.cmake adds
                      PebbleOS itself
cmake/PebbleOSConfig.cmake
                      find_package(PebbleOS), for applications
samples/              applications other than the firmware, each showing
                      one part of PebbleOS
cmake/toolchain/      the bare-metal ARM and RISC-V, and host toolchains
tools/cmake/          the generators the build shells out to
pebble/tools/cmake/   the firmware's own generators: resources, bundle, SDK
```

The unit tests are a CMake project of their own, built for the host out of
their own build directory; see {doc}`../tests/unit`. The waf under `pebble/sdk/` is
not used to build anything here: it is packaged into the SDK for app
developers to build their own projects with; see {doc}`../../sdk/building`.

```{toctree}
:hidden:

cmake.md
devicetree.md
kconfig.md
applications.md
rust.md
```
