# Pebble Firmware

The Pebble watch firmware, under `pebble/`, is three applications built on
PebbleOS, each like any other application (see
{doc}`../development/build_system/applications`), from its own directory:

`pebble/apps/normal`
: The firmware, with everything below.

`pebble/apps/prf`
: The recovery firmware (PRF), a minimal one kept in its own slot: it
  pairs with the phone, from a QR code, so that the phone reinstalls the
  firmware.

`pebble/apps/mfg`
: The manufacturing firmware, which boots into the factory test menu.

Each one has its own configuration (`Kconfig`, `prj.conf`, `boards/`) and
`resources/`, and they share the code of `pebble/apps/common`, which adds on
top of PebbleOS:

Services
: `pebble/apps/common/services`, the watch's features: they own shared resources, persist state, talk to
  the phone and feed events to apps.

Application framework
: `pebble/apps/common/applib` is the API watch apps are written against, from windows
  and layers to graphics and text. Its exported part is the
  {doc}`Application SDK <../sdk/index>`.

Watch apps
: System apps (launcher, settings, notifications, health, …) are built
  into the firmware from `pebble/apps/normal/system`; third-party watchfaces, apps and
  background workers are installed from the phone. They run unprivileged;
  {doc}`../sdk/how_it_works` describes the boundary.

Next to the applications, `pebble/` holds the shared headers
(`include/pebble/`), subsystems (`subsys/`), CMake modules (`cmake/`), and
`sdk/`, `tools/` and `tests/`. The shared code is a library, like a
subsystem: what an application builds of it follows from its Kconfig, and
it has no configuration of its own.

A header used outside its own directory lives in `include/pebble/`, at the
path of its sources, and is included as `<pebble/...>`: `include/` is the
only include root in the firmware's tree, next to the build directory for
generated headers. Headers private to a directory stay next to
its sources and are included by relative path.

Its main thread serves a work queue: services and drivers queue calls to
it, and publish what changes on channels that the code on each thread,
the app's included, subscribes to. Only one app and one worker run at a
time.

A **platform** is what watch apps see: display
size, shape and colors, and capabilities; boards of the same watch model
share one.

The {doc}`../playground` runs it in the browser.

```{toctree}
:maxdepth: 1

boot.md
```
