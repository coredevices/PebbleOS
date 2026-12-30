# Boot

`pebble/subsys/boot/` is the firmware side of the interface with the
bootloader: the boot bits, in `pebble/boot/bootbit.h`, and the bootloader
version, in `pebble/boot/version.h`. The boot bits live where the bootloader
keeps them, in the memory that survives a reset, the `retained` role of the
[non-volatile memory class](../drivers/nvmem.md).

| | |
| --- | --- |
| Directory | `pebble/subsys/boot` |
| Header | `pebble/boot/bootbit.h`, `pebble/boot/version.h` |
| Kconfig | `CONFIG_BOOT` |

## Bootloaders

A board picks the bootloader its watches run:

| Kconfig | Bootloader |
| --- | --- |
| `CONFIG_BOOT_LEGACY` | The original firmware's: copies the firmware, or the recovery firmware, into place |
| `CONFIG_BOOT_PBLBOOT` | PBLBOOT: runs the firmware in place from one of two slots, else the recovery firmware |
| `CONFIG_BOOT_NONE` | None, as in an emulator: the boot bits are the firmware's alone |

The choice also decides the bootloader image a build flashes ahead of the
firmware and, with PBLBOOT, how the firmware is linked and packed: in place
from the slot `CONFIG_FIRMWARE_SLOT` selects, after the image header the
build adds.

## Boot bits

The boot bits are one 32-bit word at `CONFIG_BOOT_BOOTBITS_OFFSET` in the
retained memory, which the firmware and the bootloader both read and write.
A bootloader in the field cannot be assumed to be updated, so the positions
never change:

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `INITIALIZED` | The bootloader has set the boot bits up |
| 1 | `NEW_FW_AVAILABLE` | A new firmware waits for the bootloader to install it |
| 2 | `NEW_FW_UPDATE_IN_PROGRESS` | The bootloader is installing a new firmware |
| 3–4 | `FW_START_FAIL_STRIKE_*` | Count of firmware start failures, which the bootloader keeps |
| 5–6 | `RECOVERY_LOAD_FAIL_STRIKE_*` | Count of recovery firmware start failures |
| 7 | `RECOVERY_START_IN_PROGRESS` | The bootloader is starting the recovery firmware |
| 9 | `SOFTWARE_FAILURE_OCCURRED` | The firmware failed and reset, a strike for the bootloader |
| 11–13 | `RESET_LOOP_DETECT_*` | Count of resets the bootloader keeps, which the firmware clears once up |
| 14 | `FW_STABLE` | The firmware has run long enough: the bootloader clears the strikes |
| 15 | `NEW_FW_INSTALLED` | The bootloader installed a new firmware |
| 17 | `FORCE_PRF` | The bootloader starts the recovery firmware |
| 18 | `NEW_PRF_AVAILABLE` | A new recovery firmware waits for the firmware to install it |
| 20 | `FORCE_DFU` | The bootloader enters its USB DFU mode |
| 21–22 | `PRF_UPDATE_FAIL_STRIKE_*` | Count of failed copies of the new recovery firmware |

The counts are binary numbers over their bits, least significant first, and
are read and written whole with `bootbit_fw_fail_count_get()` and the
like. `bootbit_test_and_clear()` consumes a one-shot flag.

Bits 8, 10, 16, 19 and 23 to 31 are free. Earlier firmware gave some of them a
meaning, so a new flag takes bit 23 or above. A change to either side is
mirrored on the other.

## Bootloader version

`boot_version_get()` reads the version PBLBOOT stores at the end of its
flash partition, or the word the legacy bootloader writes at
`CONFIG_BOOT_VERSION_OFFSET` in the retained memory. Without a bootloader
there is no version to read.
