# Disk

A disk is block storage read and written by whole sectors of one size,
numbered from 0: what a file system or the USB mass storage function (see
{doc}`USB <../subsystems/usb>`) sits on. The class only checks that the
sectors are on the disk, that it is ready and that it takes writes; how a
driver stores them, erase blocks and caching included, is its own. A write may
stay in the driver until `pbl_disk_sync()`. The class does not serialize
calls: a driver that cannot take them from several threads at once serializes
them itself.

| | |
| --- | --- |
| Directory | `drivers/disk` |
| Header | `pbl/drivers/disk.h` |
| Kconfig | `CONFIG_DISK`, enabled by the application |
| Role | `SD_CARD` |
| Sample | {doc}`../samples/subsys/usb/msc` |
| API | {apidoc}`API reference <drivers_disk>` |

## Drivers

| Driver | Device | Kconfig |
| --- | --- | --- |
| RAM disk | `pbl_disk_ram` (`pbl/drivers/disk/ram.h`) | `CONFIG_DISK_RAM` |
| SD card | `<host>_disk` (`pbl/drivers/disk/mmc.h`) | `CONFIG_DISK_MMC` |

The RAM disk has no hardware to describe, so it is not a devicetree node: the
driver defines its one device, `CONFIG_DISK_RAM_SIZE` KiB of the
application's RAM in 512-byte sectors, zeroed at boot.

A disk whose medium can be removed is there with or without it: without, its
calls fail with `-ENXIO`, and its driver tells the listeners added with
`pbl_disk_add_listener()` when a medium comes or goes. The FAT file system
mounts the new medium at the next access, and files left open on the old one
fail.

The SD card disk is the card behind an {doc}`MMC host <mmc>`, one for each
enabled host node: `dt_sdmmc1_disk` for the host `sdmmc1`. It identifies an SD
card (SDSC, SDHC or SDXC), selects it and brings it to the widest bus and the
fastest timing both it and the host take, up to SD high-speed. The card is its
medium: it looks for one at boot, when the card detect of the host changes,
every second on a host that cannot tell, and after a transfer failed. Its
sectors are the card's 512-byte blocks, and a write returns once the card has
programmed it. A buffer the host cannot take, not aligned to a data cache
line, costs a copy: reads go to the aligned part of the buffer and are moved
down, writes go through a bounce buffer of `CONFIG_DISK_MMC_BOUNCE_SECTORS`
sectors at a time.

On a host with `cap-power-off-card`, a card not used for 3 seconds is powered
off, and identified again at the next transfer, which takes longer. If it is
another card by then, that transfer fails and the listeners hear of a new
medium.

`SD_CARD` is the disk of the board's SD card slot.
