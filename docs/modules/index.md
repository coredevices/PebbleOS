# Modules

Code PebbleOS builds on but does not maintain is kept out of the
repository, in modules: repositories `pbl` fetches for the builds that
select them ({doc}`../pbl/modules`). What builds each of them into the
firmware lives under `modules/`: a `CMakeLists.txt`, the Kconfig options
of the module and the symbol that says its sources are needed,
`MODULE_<NAME>`. Some are forks under
[coredevices](https://github.com/coredevices) carrying PebbleOS changes.

## Components

| Component | Used for | License |
| --- | --- | --- |
| [CMSIS](https://github.com/ARM-software/CMSIS_5) | Arm Cortex-M core headers, for the nRF52840 MDK | Apache-2.0 |
| [nrfx](https://github.com/NordicSemiconductor/nrfx) | nRF52840 MDK and HAL headers, for the NimBLE radio driver | BSD-3-Clause |
| [NimBLE](https://github.com/coredevices/mynewt-nimble) | Bluetooth Low Energy host stack (fork) | Apache-2.0 |
| [FatFs](https://github.com/coredevices/fatfs) | FAT file systems on disks (fork) | BSD-1-Clause |
| [LVGL](https://github.com/lvgl/lvgl) | Graphics library, for applications; see {doc}`lvgl` | MIT |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | Cryptography | Apache-2.0 OR GPL-2.0-or-later |
| [Moddable](https://github.com/coredevices/moddable) | XS JavaScript engine (fork); see {doc}`moddable` | LGPL-3.0-or-later AND Apache-2.0 |
| [picolibc](https://github.com/picolibc/picolibc) | C library | BSD-3-Clause AND BSD-2-Clause |
| [nanopb](https://github.com/nanopb/nanopb) | Protocol Buffers encoding | Zlib |
| [Speex](https://github.com/xiph/speex) | Voice audio codec | BSD-3-Clause |
| [uPNG](https://github.com/coredevices/upng) | PNG and APNG decoding (fork) | Zlib |
| [uzlib](https://github.com/coredevices/uzlib) | Deflate decompression (fork) | Zlib |
| [QR-Code-generator](https://github.com/nayuki/QR-Code-generator) | QR code rendering | MIT |
| [TinyMT](https://github.com/MersenneTwister-Lab/TinyMT) | Pseudorandom numbers | BSD-3-Clause |
| [iconography](https://github.com/pebble-dev/iconography) | System icons | Apache-2.0 |

The `nonfree` module holds the vendor binaries and libraries the hardware
needs but that are not open source: the nRF Fuel Gauge library, the
CST816 touch controller firmware, the GH3x2x heart rate algorithms and the
SF32LB52 Bluetooth controller patches. Each
keeps its vendor's license.

## Adding or updating a component

{doc}`../pbl/modules` tells how a module is added and moved to another
revision.

Every component is also described in `modules/sbom.yml`: its name,
supplier, license, the module it is in and the commit of that module.
That metadata feeds the {doc}`sbom`, and CI checks it against
the manifest: a module without an entry, or an entry whose commit does not
match the module's revision, fails the check. Update the entry along with
the revision:

```shell
python3 tools/cmake/sbom.py check
```

```{toctree}
:hidden:

lvgl.md
moddable.md
sbom.md
```
