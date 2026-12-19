# STM32L5

`drivers/crypto/stm32l5.c` (`CONFIG_CRYPTO_STM32L5`, default with an enabled
`st,stm32l5-aes` node) drives the AES coprocessor of the STM32L5 for
AES-128/256 in ECB mode. The coprocessor has no 192-bit keys: the driver
declines them, and the subsystem computes them in software.

The CPU writes each block to the coprocessor and reads the result back, so
callers may pass any buffer. Every request, at most eight blocks, runs with
interrupts locked and the clock enabled, loading the key each time, so the
coprocessor needs no owner. Decryption first derives the last round key
from the key, which the coprocessor does in its own pass.

## Performance

At 110 MHz, in cycles per call (`crypto bench`):

| Bytes | AES-128 enc hw | AES-128 enc sw | AES-128 dec hw | AES-128 dec sw |
| ---: | ---: | ---: | ---: | ---: |
| 16 | 1490 | 1380 | 1700 | 1340 |
| 32 | 1890 | 2540 | 1970 | 2640 |
| 64 | 2350 | 5060 | 2620 | 5430 |
| 256 | 6500 | 19500 | 6830 | 21700 |
| 1024 | 24800 | 77100 | 26200 | 86500 |
| 4096 | 97900 | 307500 | 103800 | 344400 |

A single block is faster in software, so the `CONFIG_CRYPTO_AES_HW_MIN_LEN`
default of 32 suits it.
