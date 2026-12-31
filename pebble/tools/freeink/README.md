# Optional FreeInkType system fonts

Stock builds use the original system fonts. FreeInkType reproduces their
pixels and spacing with a fixed-size model. Choose a prebuilt ZIP or a
model directory generated for your board. Keep both outside the source
tree. PebbleOS cannot load the reader's `.inkpack` add-ons or the FreeInk
SDK's scalable `.inkfont` outlines.

## Reference builds

The [watch measurements](https://font.ink/#watch-results) used the system
fonts, extra characters and compressed menu translations together.

| Platform | Unique characters before | With FreeInkType | Menu locales added | Combined flash saved |
| --- | ---: | ---: | ---: | ---: |
| Basalt | 585 | 990 | 8 | 10 KB |
| Flint | 1,833 | 2,701 | 16 | 42 KB |
| Emery | 1,833 | 3,528 | 19 | 22 KB |

English was already built in. The additions include regional variants and
partial translations. On Emery, regular and bold Gothic each gained 375
characters at 14, 18, 24, 28 and 36 px, including Cyrillic and symbols.

Savings are rounded decimal KB across the app and system resources. On
Emery, resources shrank by 98 KB and the app grew by 76 KB. The two
regions have separate limits. See the [matched builds](https://github.com/Free-Ink/FreeInkType/blob/main/docs/reproducing.md#matched-watch-builds)
for exact sizes.

## Build with prebuilt fonts and menus

Place `FreeInkType-Pebble-0.1.0.zip` next to the PebbleOS checkout. From the
checkout root with the normal build environment active, run

```sh
pbl -b build-flint configure --board asterix -DCONFIG_RELEASE=y \
  -DFREEINK_SYSTEM_ZIP:FILEPATH="$PWD/../FreeInkType-Pebble-0.1.0.zip" \
  pebble/apps/normal
pbl -b build-flint build
```

Use `asterix` for Flint, `snowy@dvt` for Basalt or `obelix@pvt` for Emery.
Use a fresh build directory per board. CMake verifies the archive against
the SHA-256 in [freeink.cmake](../../cmake/freeink.cmake) and extracts
the matching platform into the build directory. This works offline and
requires neither the training CLI nor PyTorch. If verification fails,
check the kit version and obtain an intact copy.

When updating the kit, verify the new model on all three platforms before
changing the version and checksum together. Keep the ZIP out of Git.

## Train a custom model

Start with a stock normal build and a separate output directory for the
modified firmware. This example uses Flint. Run the commands from the
PebbleOS root with the build environment active.

```sh
pbl -b build-stock configure --board asterix -DCONFIG_RELEASE=y pebble/apps/normal
pbl -b build-stock build
```

Install the standalone FreeInkType CLI with its `pebble` extra in a
separate Python environment. Set `FIT` to the path of its `freeinktype`
executable. A stock-only fit needs no extra fonts or translations.

```sh
"$FIT" pebble train --stock build-stock -o build-model
"$FIT" pebble verify build-model --stock build-stock --source . --sanitize
pbl -b build-fit configure --board asterix -DCONFIG_RELEASE=y \
  -DFREEINK_SYSTEM_DIR:PATH="$PWD/build-model" pebble/apps/normal
pbl -b build-fit build
"$FIT" pebble verify build-model --stock build-stock --source . --build build-fit
```

For a Cyrillic fit, add `--fonts /path/to/fonts` to `train`. For offline
menus, add `--packs /path/to/packs` to both `train` and `verify`. Use
the same menu inputs throughout. Basalt also needs `--emoji-dir` pointing
to Flint's extracted `fonts` directory for missing monochrome menu icons.
The [FreeInkType input guide](https://github.com/Free-Ink/FreeInkType/blob/main/docs/reproducing.md#inputs)
lists source versions and checksums.
The reference menu profiles cover `asterix` (Flint), `snowy@dvt` (Basalt)
and `obelix@pvt` (Emery).

Only use trusted inputs. The firmware compiles generated C includes.
The resource step checks the model files and the original font hashes before
replacing any font body. A change to stock fonts requires a new fit.
Rebuild the menus when the message template or pack release changes.
To return to stock, use a fresh build directory or clear both cached options with
`-DFREEINK_SYSTEM_ZIP:FILEPATH= -DFREEINK_SYSTEM_DIR:PATH=`.

## What changes on the watch

Font keys stay the same. The resource builder leaves a one-byte placeholder
for each original font and adds the model to the system resources. It
preserves the order of the existing packed resources. The generated
identifiers for the following built-in and file resources can move.

Apps measure text using read-only advance weights. A draw that misses the
cache calls the kernel with a checked destination buffer. The kernel guards
the shared decoder and recent masks with a mutex. For a nonresident glyph
it reads one 256-byte group from system resources. If a read fails, the
internal Gothic face can still draw a fallback character. The wide mask
shares the existing font cache's offset table storage. Custom app fonts
and installed language packs use their existing decoders.

An optional compressed catalog adds choices to Settings → Display →
Language. English and the installed pack slots retain their original
preference values. An unavailable saved language resets to English.
The pack list reports 0xff when no installed pack is active. Read the
locale from WatchVersion to identify a built-in language. A missing
translation falls back to English. The watch expands each string into
the existing gettext buffer.

Measure `pebbleos.bin` and `system_resources.pbpack` separately. The app
grows while the packed resources shrink. Check both limits on each board.

## Check the integration

Run `python -m pytest pebble/tools/tests/test_freeink_assets.py` without
any model. The unit suite covers the shared cache, read failures and
language preferences. The SDK integration app measures and draws text
from an unprivileged task. Run the notification and language tests below
with a trained model and a working QEMU setup. For Flint, configure the
normal app with

```sh
pbl -b build-sim configure --board qemu_pebble/m4 \
  -DCONFIG_PLATFORM_FLINT=y -DCONFIG_NIMBLE_HCI_DRIVER=y \
  -DFREEINK_SYSTEM_DIR:PATH="$PWD/build-model" pebble/apps/normal
pbl -b build-sim build qemu_image_micro qemu_image_spi
```

Use `qemu_pebble/m4` with `CONFIG_PLATFORM_BASALT` for Basalt and
`qemu_pebble/m33` with `CONFIG_PLATFORM_EMERY` for Emery. Match the
model with the chosen platform.

```sh
FREEINK_OUTPUT="$PWD/build-shots" FREEINK_CASES=settings \
  pbl -b build-sim itest --no-build --bt-hci virtual --integration \
  pebble/tests/integration/notifications/test_freeink.py
```

* `settings` captures Cyrillic at all notification settings and compares
  the default size with the system setting.
* `accents` checks precomposed and decomposed text. Set `FREEINK_KANA=1`
  for a model with Japanese kana.
* `languages` captures the number sign, star, Russian, Ukrainian and Hebrew.
  Use `FREEINK_KANA=1`, `FREEINK_ARABIC=1` or `FREEINK_EAST=1` for the
  scripts in your fit.
* `parity` captures Latin and emoji. First run it on a stock emulator.
  On the new build, use another output directory and set `FREEINK_BASELINE`
  to the saved stock images. The test requires identical RGB pixels.

With built-in menus, start a fresh emulator without installed language packs
and check every locale through the watch protocol.

```sh
FREEINK_MENU_CATALOG="$PWD/build-model" FREEINK_MENU_PROOF="$PWD/build-menus" \
  pbl -b build-sim itest --no-build --bt-hci virtual --integration \
  pebble/tests/integration/system/test_freeink_languages.py
```

On a fresh emulator, test switching between an installed Russian pack,
built-in German and English with a paired virtual phone. The test checks
both the active slot and the reported locale.

```sh
FREEINK_MENU_CATALOG="$PWD/build-model" FREEINK_RUSSIAN_PACK=/path/to/ru_RU.pbl \
  pbl -b build-sim itest --no-build --bt-hci virtual --integration \
  pebble/tests/integration/bluetooth/test_freeink_slots.py
```

These tests cover display behavior and menu selection. Use physical
hardware for timing and energy measurements.
