# PebbleOS

PebbleOS is the operating system running on Pebble smartwatches.

## Organization

- `docs`: project documentation
- `drivers`: hardware drivers
- `pebble`: the Pebble watch firmware built on PebbleOS
- `pebble/apps`: its applications, `normal` (the firmware), `prf` (recovery)
  and `mfg` (manufacturing), each with its configuration and resources;
  `common` is the code they share
- `pebble/include/pebble`: headers shared across directories, included as `<pebble/...>`
- `pebble/sdk`: application SDK generation files
- `pebble/tools`: tools and generators of the Pebble application: resources,
  app SDK, bundles
- `pebble/tests`: unit and integration tests of the Pebble application
- `samples`: other applications built on PebbleOS, e.g. `hello_world`
- `subsys`: OS subsystems, e.g. logging
- `tests`: OS tests, by kind: `unit`, `integration`, `conformance`, `fuzz`
- `third_party`: third-party code in git submodules, also includes glue code
- `tools`: a variety of tools or scripts used in multiple areas, from build
  system, tests, etc.
- `tools/libs`: Python packages used in multiple areas, e.g. log dehashing,
  console, etc.
- `tools/libs/pbl-cli`: the `pbl` developer CLI
- `tools/cmake`: generators the CMake builds shell out to
- `pebble/sdk/waftools`: waf plugins bundled into the SDK app developers build with

## Documentation

Contributor documentation lives in `docs/` (published at
https://pebbleos.readthedocs.io). Prefer pointing to or extending those
pages over duplicating knowledge here: `docs/community/contributing.md`
(DCO, commit and AI-usage rules), `docs/pbl/` (the `pbl`
CLI, one page per command, and `extending.md` for how to extend it),
`docs/sdk/exporting.md` (SDK export machinery),
`docs/development/emulation/emulator.md` (emulator workflow),
`docs/development/tests/integration.md` (pytest suite on QEMU and devices).

## Code style

- clang-format for C code, the version pinned in `requirements.txt`; other
  versions format some lines differently and fail CI
- ruff for Python code
- Keep code comments short and concise. Extended descriptions can be kept in
  the Git commit message.
- Do not put references to issues in the code, only add those to the Git commit message.

## Logging

- `PBL_LOG_WRN` / `PBL_LOG_ERR` are for warnings and errors — use them as
  the names suggest.
- Default to `PBL_LOG_DBG` for routine lifecycle / state-transition logs.
  Reserve `PBL_LOG_INFO` for events that genuinely warrant attention in a
  default-level log capture; if a code path can fire repeatedly under
  normal use (e.g. play/pause spam, frequent state changes), it must not
  log at INFO.

## Firmware development

- Configure: `pbl configure --board BOARD_NAME APP`

  - Board names can be obtained from `pbl configure --help`
  - `APP` is the application directory: `pebble/apps/normal` (firmware),
    `pebble/apps/prf` (recovery), `pebble/apps/mfg` (manufacturing) or a
    sample
  - `-DCONFIG_RELEASE=y` enables release mode

- Build firmware: `pbl build`
- Run tests: `pbl test`

## Hardware on this host

- `pbl lab --json` lists the watches, power supplies and dongles wired to
  this host (from its lab file), whether their ports are there, which one
  runs the build, and which session holds each port. Check it instead of
  guessing serial ports; device commands take their ports from it.
- `pbl power on` powers the build's watch from its lab supply and keeps it
  powered in the background until `pbl power off`; meanwhile
  `pbl power measure --json`, or `start`/`stop` around other work, measure
  its current. Power it off when done: it blocks itest on that watch. See
  `docs/pbl/power.md`.
- A port held by another session is in use: wait, with `--wait [SECONDS]` on
  the command, or ask, never kill the holder. See `docs/pbl/lab.md`.

## Submodules in agent workspaces

The submodules are large. In disposable or isolated agent workspaces, do not
initialize every submodule recursively. Initialize only the submodule needed
for the current build or task, using a shallow clone:

```
git submodule update --init --depth 1 -- path/to/submodule
```

Add `--recursive` only when that specific submodule requires its own nested
submodules. If a task needs submodule history, deepen only that submodule.
Workspace providers should reuse local Git object stores and copy-on-write
checkouts when available; agents must not symlink a writable submodule checkout
from another workspace because that breaks workspace isolation.

## Adding a new SDK function

Exposing a function to third-party apps requires three coordinated changes
(applib wrapper + syscall, declaration in `pebble/sdk/include/pebble/api/`
plus a slot in `pebble/sdk/exports.tbl`, SDK revision bump) — the firmware
build alone won't surface it to apps. Follow
`docs/sdk/exporting.md` whenever an `applib/` function should
become callable from user apps.

## Git rules

Main rules:

- Commit using `-s` git option, so commits have `Signed-Off-By`
- Always add an `Assisted-by: LLM` trailer; never name the model, tool or vendor
  (no `Co-Authored-By` lines)
- Commit in small chunks, trying to preserve bisectability
- Commit format is `area: short description`, with longer description in the
  body if necessary
- Run `gitlint` on every commit to verify rules are followed
- Follow the pull request and AI rules in `docs/community/contributing.md`
- End the body with one line for the release notes, written for watch owners:
  `Explainer: <what changes for the person wearing the watch>`, or
  `User-facing: no` for builds, tests, refactors, tooling and internal fixes.
  Example: `Explainer: Notification banners show the group chat and sender`

Others:

- If fixing Linear or GitHub issues, include in the commit body a line with
  `Fixes XXX`, where XXX is the issue number.
