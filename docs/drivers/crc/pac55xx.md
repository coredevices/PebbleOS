# PAC55XX

`drivers/crc/pac55xx.c` (`CONFIG_CRC_PAC55XX`, default with an enabled
`qorvo,pac55723-crc` node) drives the CRC unit of the PAC55XX. The unit
computes CRC-16 and CRC-8 only, so the driver implements CRC-16/XMODEM and
leaves CRC-32 to software.

As the other drivers do, it bursts up to 256 bytes under `pbl_irq_lock()`,
writing the running value to the seed register, which loads it, so the unit
needs no owner. It takes each 32-bit word from its least significant byte,
in memory order, then the bytes past the last word one at a time, reseeded
from the result of the words, so a call processes the whole buffer. A read
of the result right after the last write can return the value from before
that write, so the driver puts a barrier between them.

## Performance

At 150 MHz a call costs about 600 cycles of setup, then about 6 cycles per
byte against about 68 for the software table. The burst runs from RAM: from
flash, with its wait states, its speed depends on where the loop lands in the
flash cache, from 5 to 14 cycles per byte across builds. The unit and the
software break even around 8 bytes, which sets the `CONFIG_CRC_HW_MIN_LEN`
default of 8 with this driver.

## Self-test

On first use the driver checks CRC-16/XMODEM against a fixed test vector,
in one burst and resumed across two split inside a word, and disables
itself on a mismatch, logging an error. The software path then serves every
request.
