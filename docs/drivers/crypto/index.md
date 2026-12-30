# Crypto

Crypto drivers accelerate the {doc}`crypto subsystem <../../subsystems/crypto>`
with a hardware hash or cipher engine. They are optional: without one, the
subsystem computes everything in software.

## Interface

The crypto engine class, `struct pbl_crypto`, sits under `CONFIG_CRYPTO_HW`,
which the application enables. Its drivers implement the operations their
hardware covers, selecting the matching hidden symbol, and the subsystem
calls the engine of the `crypto` role:

| Symbol | Operation | Functions |
| --- | --- | --- |
| `CONFIG_CRYPTO_SHA256_HW_ACCEL` | `sha256_blocks` | `pbl_crypto_sha256_blocks()` |
| `CONFIG_CRYPTO_AES_HW_ACCEL` | `aes_ecb` | `pbl_crypto_aes_ecb_encrypt()`, `pbl_crypto_aes_ecb_decrypt()` |

The SHA-256 operation compresses whole 64-byte blocks into a running
chaining value; the AES one takes the raw key and a run of 16-byte
blocks. Each returns how many blocks it processed.

Returning fewer blocks than given is always allowed: the subsystem finishes
in software. The class returns 0 before the device is ready, and a driver
whenever the hardware cannot be used, so callers never see a failure. Drivers do not
check their own results: the subsystem's
{doc}`self-test <../../subsystems/crypto>` does. The subsystem only calls a driver for runs of at least
`CONFIG_CRYPTO_SHA256_HW_MIN_LEN` or `CONFIG_CRYPTO_AES_HW_MIN_LEN` bytes.

The subsystem includes `include/pbl/drivers/crypto.h`, where the engine is
opaque. Crypto drivers include `include/pbl/drivers/crypto/driver.h`, which
adds the engine structure, its operations and the class state and
initializer macros.

## Implementations

```{toctree}
:maxdepth: 1

nrf_cracen.md
sf32lb.md
stm32l5.md
```

The {apidoc}`API reference <drivers_crypto>` documents the interface.
