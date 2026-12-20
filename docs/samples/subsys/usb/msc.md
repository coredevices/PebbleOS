# USB: Mass storage

This sample is a USB disk: a RAM disk (`CONFIG_DISK_RAM`) that the sample
formats at boot with a FAT file system, labelled `PEBBLEOS`, holding a
`README.TXT`, then gives the host as the logical unit of the mass storage
function. The host mounts it as any USB drive; what it writes is lost when
the board resets. With `CONFIG_SAMPLE_READ_ONLY`, the host may only read it.

Connect the board's USB device port to a computer; on macOS:

```shell
diskutil list external
cat /Volumes/PEBBLEOS/README.TXT
dd if=/dev/urandom of=/Volumes/PEBBLEOS/test.bin bs=1k count=128 && sync
diskutil eject PEBBLEOS
```

With `CONFIG_SAMPLE_DISK_SD_CARD`, the disk is instead the card in the
board's SD card slot, the `sd_card` role, as it is: the sample is then a card
reader, and mounts no file system, since the card belongs to the host. The
slot can be empty at boot, and cards can be swapped where the board detects
them: the host sees a drive without a medium, then the new card, and the
console tells each card that comes and goes.

```shell
pbl configure --board sf32lb57_dpi_hdk samples/subsys/usb/msc -DCONFIG_SAMPLE_DISK_SD_CARD=y
```

The integration tests in `tests/integration/usb/test_msc.py` run on this
sample with its RAM disk (see {doc}`../../../development/tests/integration`).

```{pebbleos-sample}
:path: samples/subsys/usb/msc
:sources: src/main.c
:output:
```
