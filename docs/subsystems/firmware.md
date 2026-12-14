# Firmware

`subsys/firmware/` hands drivers the blobs they load into their hardware,
such as FPGA bitstreams or controller patches. Its public API is
`include/pbl/firmware/firmware.h`. It is built with `CONFIG_FIRMWARE`, which
the drivers that load blobs select.

A driver asks for a blob by name with `pbl_firmware_request()` and gives it
back with `pbl_firmware_release()` once loaded. The name is a path such as
`vendor/part.bin` and says nothing about where the blob comes from, so
drivers stay the same as sources are added. A driver whose blob depends on
the board takes the name from the `firmware-name` property of its devicetree
node.

## Built-in blobs

The blobs named in `CONFIG_FIRMWARE_BUILTIN`, separated by spaces, are built
into the image: the build embeds each file with `#embed`, found by its name
in the directories given to the compiler with `--embed-dir`. A board lists
the blobs its devices need:

```kconfig
config FIRMWARE_BUILTIN
    default "vendor/part.bin"
```

A name missing from every directory fails the build. Requesting one that is
not built in returns `-ENOENT`.
