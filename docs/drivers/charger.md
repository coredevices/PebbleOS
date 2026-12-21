# Charger

A charger reports whether external power is present, the charge status and
the battery voltage, current and temperature, and turns charging on and off.
Measuring the battery and turning charging on and off are optional: a charger
that does neither returns `-ENOTSUP`. Every listener added with
`pbl_charger_add_listener()` hears external power come and go.

Users include `include/pbl/drivers/power/charger.h`, where the charger is
opaque. Charger drivers include `include/pbl/drivers/power/charger/driver.h`,
which adds the charger structure, its operations, the class state and
initializer macros and the external power report.

| | |
| --- | --- |
| Directory | `drivers/power/charger` |
| Headers | `pbl/drivers/power/charger.h`, `pbl/drivers/power/charger/driver.h` |
| Kconfig | `CONFIG_CHARGER`, enabled by the application |
| Role | `CHARGER` |
| Sample | {doc}`../samples/drivers/charger` |
| API | {apidoc}`API reference <drivers_charger>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Awinic AW32001, measuring the battery voltage alone | `awinic,aw32001` | `CONFIG_CHARGER_AW32001` |
| Maxim MAX14690, measuring the battery voltage alone | `maxim,max14690` | `CONFIG_CHARGER_MAX14690` |
| Nordic nPM1300 | `nordic,npm1300` | `CONFIG_CHARGER_NPM1300` |
| SiFli SF32LB57 PMU, external power and charge status only | `sifli,sf32lb57-pmuc` | `CONFIG_CHARGER_SF32LB57` |
| Simulator | — | `CONFIG_CHARGER_SIM` |
