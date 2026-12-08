# CRC

CRC drivers accelerate the {doc}`CRC subsystem <../../subsystems/crc>` with
a hardware CRC unit. They are optional: without one, the subsystem computes
every CRC in software.

## Interface

The CRC unit class, `struct pbl_crc`, sits under `CONFIG_CRC_HW`, which the
application enables. Its drivers select the hidden `CONFIG_CRC_HW_ACCEL`
symbol and implement one operation per algorithm the hardware computes,
leaving the others out. Each takes a running value and a buffer, processes a
prefix of it, and returns its length in bytes. A CRC-16 or CRC-32 operation
may process any length, the whole buffer when the unit can take its last
bytes one at a time; the legacy checksum, defined on 32-bit words, is
processed in whole words.
The subsystem calls the unit of the `crc` role.

The subsystem includes `include/pbl/drivers/crc.h`, where the unit is
opaque. CRC drivers include `include/pbl/drivers/crc/driver.h`, which adds
the unit structure, its operations and the class state and initializer
macros.

Returning less than the full length is always allowed: the subsystem
finishes in software. The class returns 0 before the device is ready, as
when its self-test failed, and for an algorithm the driver leaves out, and a
driver returns 0 whenever the hardware cannot be used for any other reason,
so callers never see a failure.

## Implementations

```{toctree}
:maxdepth: 1

pac55xx.md
sf32lb.md
stm32.md
```

The {apidoc}`API reference <drivers_crc>` documents the interface.
