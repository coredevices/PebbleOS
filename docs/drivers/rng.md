# RNG

A random number generator returns random words from a hardware entropy
source.

Users include `include/pbl/drivers/rng.h`, where the generator is opaque.
RNG drivers include `include/pbl/drivers/rng/driver.h`, which adds the
generator structure, its operations and the class state and initializer
macros.

| | |
| --- | --- |
| Directory | `drivers/rng` |
| Headers | `pbl/drivers/rng.h`, `pbl/drivers/rng/driver.h` |
| Kconfig | `CONFIG_RNG`, enabled by the application |
| Role | `RNG` |
| Sample | {doc}`../samples/drivers/rng` |
| API | {apidoc}`API reference <drivers_rng>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| GD32 TIMER | `gd,gd32e507-timer-irc40k` | `CONFIG_RNG_GD32_TIMER` |
| Nordic nRF5 | `nordic,nrf52832-rng` | `CONFIG_RNG_NRF5` |
| Nordic nRF54L CRACEN | `nordic,nrf54l15-cracen`, `nordic,nrf54lm20a-cracen` | `CONFIG_RNG_NRF_CRACEN` |
| SiFli SF32LB | `sifli,sf32lb52-trng` | `CONFIG_RNG_SF32LB` |
| SiFli SF32LB | `sifli,sf32lb57-trng` | `CONFIG_RNG_SF32LB` |
| ST STM32 | `st,stm32-rng` | `CONFIG_RNG_STM32` |
| Raspberry Pi RP2350 | `raspberrypi,rp2350-trng` | `CONFIG_RNG_RP2350` |
| QEMU | — | `CONFIG_RNG_QEMU` |
| POSIX | — | `CONFIG_RNG_POSIX` |
