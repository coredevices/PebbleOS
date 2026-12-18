# Input

Input drivers report key, encoder and pointer events to the
{doc}`input subsystem <../subsystems/input>`, which hands them to its
listeners. Their devices are of the input class. Touchscreens have the
{doc}`touchscreen <touch>` class.

Users include `include/pbl/drivers/input.h`, where the input device is
opaque. Input drivers include `include/pbl/drivers/input/driver.h`, which adds
the input device structure, its operations, the class state and initializer
macros.

| |
| --- | --- |
| Directory | `drivers/input` |
| Headers | `pbl/drivers/input.h`, `pbl/drivers/input/driver.h` |
| Kconfig | `CONFIG_INPUT`, enabled by the application |
| Role | `POINTER` |
| API | {apidoc}`API reference <drivers_input>` |

## Inhibit

An input device can be inhibited, to switch it off while nothing needs it,
as a pointing device on a screen that does not use it:
`pbl_input_inhibit()` stops its reports and powers it down as far as the
hardware allows, `pbl_input_uninhibit()` powers it back up and resumes its
reports. Both are no-ops on a device already in that state, and run with
the device lock held.

Drivers that can be inhibited implement the `inhibit` and `uninhibit`
operations; the others return `-ENOTSUP`. A device starts uninhibited. Of
the drivers below, the ADBS-A320 can be inhibited: it stops reporting and,
with its `shutdown-gpios`, is held in shutdown, its LED off.

The board's pointing device, as an optical finger navigation sensor, has the
`pointer` role, so that code switching it off finds it as `POINTER`:

```yaml
pointer: trackpad
```

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| ADC keys | `adc-keys-irq` | `CONFIG_INPUT_ADC_KEYS` |
| Avago ADBS-A320 | `avago,adbs-a320` | `CONFIG_INPUT_ADBS_A320` |
| GPIO keys | `gpio-keys` | `CONFIG_INPUT_GPIO_KEYS` |
| Rotary encoder | `rotary-encoder` | `CONFIG_INPUT_ROTARY_ENCODER` |
| SDL keyboard | — | `CONFIG_INPUT_SDL` |
| TI TCA8418 | `ti,tca8418` | `CONFIG_INPUT_TCA8418` |
