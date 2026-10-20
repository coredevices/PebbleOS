# Unit tests

Unit tests live in test roots, `tests/` for the OS and
`pebble/tests/unit/` for the Pebble application (see
[](#unit-test-roots)), and run on the host (not on device or QEMU; for those, see [](integration.md)),
using a vendored copy of the [clar](https://github.com/clar-test/clar) test
framework in `tools/clar/`. Code under test is compiled for the host
together with fakes and stubs that replace hardware and OS dependencies.

## Running tests

The tests are a CMake project of their own, separate from the firmware
build because they build for the host rather than for the watch. `pbl
test` configures `build-test/`, builds every test and runs them under
ctest:

```shell
pbl test
```

Anything `pbl test` does not recognise is passed straight to ctest, so
its selection and reporting options are all available:

- `-R REGEX`: run the tests whose name matches, e.g. `pbl test -R animation`
- `-L LABEL`: run by label; every test is labelled with its directory
  (`pebble/tests/unit/ui`) and its platform (`emery`, `gabbro`, `flint`)
- `-N`: list the tests that would run instead of running them
- `--rerun-failed`: re-run only what failed last time
- `-j N`: run N tests at once (the default is one per core)
- `--stop-on-failure`: stop at the first failure instead of running on

and `pbl test`'s own options:

- `-C` / `--coverage`: collect coverage and generate an lcov HTML report at
  `build-test/lcov-html/index.html`
- `--no-images`: skip the image fixtures, which only some tests need and
  which are the slow part of a clean build
- `--build-only`: build the test binaries without running them

Each test is a standalone binary under `build-test/`, so a failing one can
be run directly or under a debugger:

```shell
gdb build-test/pebble/tests/unit/ui/test_animation/runme
```

Results are written as JUnit XML to `build-test/junit.xml`, and a
`compile_commands.json` for the tests lands in `build-test/`. The `Test`
GitHub Actions workflow (`.github/workflows/test.yml`) runs the whole suite
on pull requests that touch source, test or tooling paths.

Test binaries link against the DUMA memory checker by default, so
out-of-bounds heap accesses abort the test immediately.

## Writing a test

A test is a C file named `test_<suite>.c` in a directory of a test root,
plus a `pbl_clar_test()` entry in that directory's `CMakeLists.txt`. The clar
generator (`tools/clar/clar.py`) scans the file for functions named
`test_<suite>__<case>` — no manual registration is needed:

```c
#include <clar.h>

#include <pbl/crc/crc.h>

void test_crc32__initialize(void) {
  // optional: runs before each test case
}

void test_crc32__cleanup(void) {
  // optional: runs after each test case
}

void test_crc32__empty(void) {
  cl_assert_equal_i(pbl_crc32(0, NULL, 0), 0);
}
```

The available assertion macros (`cl_assert`, `cl_assert_equal_i`,
`cl_assert_equal_s`, `cl_must_pass`, ...) are defined in
`tests/test_includes/clar_asserts.h`.

The `CMakeLists.txt` entry declares which product sources, fakes and test
files to compile:

```cmake
pbl_clar_test(test_crc32)
```

`pbl_crc32()` lives in `libcrc`, one of the static libraries
`pbl_clar_test()` always links along with `libutil` and the
stubs library (see below). A test or stub defining one of their functions,
weak or not, replaces the library copy, since the linker only pulls an
archive member for undefined symbols.
Code that is not part of the always-linked libraries — and any fakes from
the root's `fakes/` — is listed explicitly under `SOURCES`, as paths
relative to the repository root:

```cmake
pbl_clar_test(test_pfs
  MODULES pfs
  SOURCES
    subsys/logging/hexdump.c
    tests/fakes/fake_rtc.c
)
```

Sources that travel together are grouped into modules in a root's
`modules.cmake` and pulled in by name with `MODULES`. A module may
`REQUIRES` others, whose sources come along:

```cmake
pbl_test_module(settings
  REQUIRES pfs
  SOURCES
    subsys/settings/settings.c
    subsys/settings/raw_iter.c
)
```

A module's sources are compiled with the flags of the test using it, so
platform expansion and header overrides apply as if they were listed under
`SOURCES`.

`pbl_clar_test()` (defined in `tests/pbl_test.cmake`) builds one
binary per test file/platform combination and registers it with ctest. Its
arguments:

- `SOURCE`: the test file, when it is not `<name>.c` next to the
  `CMakeLists.txt`
- `MODULES`: groups of sources declared with `pbl_test_module()`
- `SOURCES`: code under test plus any fakes from the root's `fakes/`;
  `@NAME@` in a path expands to what the platform gives for it, e.g.
  `@PLATFORM@` and `@BITDEPTH@` in the Pebble root
- `PLATFORMS`: build the test once per listed platform of its root (e.g.
  `emery gabbro`); the default is a single generic platform
- `DEFINES`, `INCLUDES`, `LIBS`: extra compile defines, include paths and
  link libraries
- `OVERRIDES`: opt-in header override directories (see below)
- `DEPENDS`: targets to build first, for a test that needs a generated
  header
- options the root adds, e.g. `TEST_IMAGES` in the Pebble root: the test
  renders against the image fixtures

A source needed by several tests is compiled once and shared between them
whenever they agree on every compile flag, so adding a test that matches an
existing one costs a single translation unit.

## Fakes, stubs and header overrides

These mechanisms replace dependencies of the code under test:

Each root has its own, which its tests see ahead of those of `tests/`.

- **Fakes** (`fakes/`): functional host implementations, e.g.
  `fake_rtc.c`, `fake_spi_flash.c`, listed under `SOURCES`.
- **Stubs** (`stubs/default/`): no-op implementations of
  dependencies the test never exercises, archived into a
  `pbl_test_stubs_*` library compiled with each test's own flags and
  linked into every test. Every definition there is weak, so a test or fake
  providing its own copy takes precedence. The library is linked ahead of
  `libutil` and `libcrc`, so it must not stub their functions
  or it would shadow them; the assert stubs are linked as an object so they
  also win over the weak `util_assertion_failed()` in `libutil`. A test
  reaching into a stub's state, e.g. `s_syscall_did_fail`, includes the
  matching `stubs/stubs_*.h` for its declaration. The few stubs left
  outside the library, e.g. `stubs_uuid.h` for `libutil` or the
  `stubs/stubs_*.c` sources, are included or listed by the tests
  that need them.
- **Spies** ([FFF](https://github.com/meekrosoft/fff), in
  `third_party/fff/fff`): a test checking how its code calls a dependency
  declares a fake with `FAKE_VOID_FUNC()` or `FAKE_VALUE_FUNC()` instead of
  hand-writing counters and argument copies. Each fake records its
  `call_count` and arguments (`argN_val`, `argN_history`) and returns
  `return_val`, or runs `custom_fake` when it must write through a pointer or
  copy something off the caller's stack. Being a strong definition, it
  replaces the default stub. List the fakes once and reset them in
  `initialize()`:

  ```c
  #include <fff.h>

  FAKE_VOID_FUNC(pbl_settings_close, struct pbl_settings_file *);
  FAKE_VALUE_FUNC(int, pbl_settings_open, struct pbl_settings_file *, const char *, int);

  #define FAKES(FAKE) FAKE(pbl_settings_close) FAKE(pbl_settings_open)

  void test_foo__initialize(void) {
    FAKES(RESET_FAKE);
    FFF_RESET_HISTORY();
  }
  ```

- **Header overrides** (`overrides/`): directories mirroring the
  source tree whose headers shadow the real ones on the include path.
  `overrides/default/` is always active for the root's tests; other
  directories are opted into per test with `OVERRIDES`. Read
  `tests/overrides/README.md` and `tests/overrides/default/README.md`
  before adding one — in particular, avoid adding to `default/`.

## Resource snapshots

Tests that load system resources, e.g. to draw text, read each platform's
pack from
`pebble/tests/unit/fixtures/resources/system_resources_<platform>.pbpack`,
with matching `resource_ids.auto.h` and `resource_version.auto.h` under
`pebble/tests/unit/overrides/default/resources/`. These are copies of
firmware build outputs, so after changing anything in `pebble/resources/`,
regenerate them and then the reference images that change:

```shell
pebble/tools/test_resource_snapshots.py
```

It configures each board in a temporary directory, so it needs the firmware
toolchain. CI runs it with `--check` and fails if the copies are out of date.

## Broken tests

`pbl_test_broken()`, called by a root before it adds its tests, lists
tests that are not built. Their `pbl_clar_test()` declarations stay where they are, so what
the test needs is still on record when someone picks it back up.

(unit-test-roots)=

## Test roots

The unit test project is `tests/CMakeLists.txt`. Its own tests, those of
the OS, see only the OS: its sources and headers, and the fakes, stubs and
overrides under `tests/`. Every other test root, listed under `tests.unit`
in `pbl.yml` and given to CMake as `PBL_TEST_ROOTS`, is a directory whose
`CMakeLists.txt` extends what its own tests see, then adds them with
`pbl_test_add_dirs()`. What a root sets stays with its tests, as CMake
scopes variables by directory:

- `PBL_TEST_INCLUDES_HEAD`, `PBL_TEST_INCLUDES_TAIL`: header directories
- `PBL_TEST_DEFINES`: preprocessor defines
- `PBL_TEST_STUB_DIRS`: directories of weak default stubs
- `PBL_TEST_OVERRIDE_DIRS`: where `OVERRIDES` are looked up
- `PBL_TEST_FIXTURE_DIR`: what `CLAR_FIXTURE_PATH` points to
- `PBL_TEST_PLATFORMS`, `PBL_TEST_PLATFORM_HOOK`: the platforms its tests
  may name, and a function giving the defines, header directories and
  source substitutions of each
- `PBL_TEST_OPTIONS`: flags its tests may give `pbl_clar_test()`, each
  bringing `PBL_TEST_OPTION_<OPTION>_DEFINES`, `_DEPENDS` and `_FIXTURES`

`pebble/tests/unit/` is the Pebble application's root. Its platforms are
the SDK platforms, it renders against the image fixtures in
`test_images/`, and its tests see the application's sources and headers.
Configuring the project with `PBL_TEST_ROOTS=tests` builds the OS tests
alone, which is how to check that they do not depend on the application.
