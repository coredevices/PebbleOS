# File system: FAT

This sample creates a FAT file system on the RAM disk, mounts it at `/disk`
with the FAT format of the {doc}`file system <../../../subsystems/fs>`, and
works with directories and files on it.

FAT files grow as they are written, so appending is a seek to the end and a
write. A rename moves a file between directories. The RAM disk is empty at
every boot, so the sample formats it first.

```{pebbleos-sample}
:path: samples/subsys/fs/fat
:sources: src/main.c
:output:
```
