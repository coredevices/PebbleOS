# Unit tests

Unit tests live in test roots, `tests/unit/` for the OS and
`pebble/tests/unit/` for the Pebble application (see
[](#unit-test-roots)), and run on the host (not on device or QEMU; for
those, see [](integration.md)), using the test framework in
`tests/unit/support/`. Code under test is compiled for the host together with fakes and stubs
that replace hardware and OS dependencies.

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
  (`pebble/tests/unit/ui`), and the application's with its platform
  (`default`, `emery`, `gabbro`, `flint`)
- `-N`: list the tests that would run instead of running them
- `--rerun-failed`: re-run only what failed last time
- `-j N`: run N tests at once (the default is one per core)
- `--stop-on-failure`: stop at the first failure instead of running on

and `pbl test`'s own options:

- `-C` / `--coverage`: collect coverage of the code under test, leaving
  `build-test/lcov.info`, an HTML report at `build-test/lcov-html/index.html`
  and a Markdown summary by area at `build-test/coverage.md`; needs lcov 2,
  and llvm-cov with clang on Linux. Only sources built into a test count
- `--no-images`: skip the image fixtures, which only some tests need and
  which are the slow part of a clean build
- `--build-only`: build the test binaries without running them
- `-r ROOT` / `--root ROOT`: build and run only the tests of this test
  root (see [](#unit-test-roots)), e.g. `pbl test -r pebble/tests/unit`;
  may be repeated

Each test is a standalone binary under `build-test/`, so a failing one can
be run directly or under a debugger:

```shell
gdb build-test/pebble/tests/unit/ui/test_animation/runme
```

A test binary runs every test it holds, or only those whose `suite.name`
matches one of the shell patterns it is given; `-l` lists them:

```shell
cd build-test/pebble/tests/unit/ui/test_animation
./runme -l
./runme 'animation.*schedule*'
```

Results are written as JUnit XML to `build-test/junit.xml`, and a
`compile_commands.json` for the tests lands in `build-test/`. The `Test`
GitHub Actions workflow (`.github/workflows/test.yml`) runs the whole suite
with coverage on pull requests that touch source, test or tooling paths. It
shows the summary on the run's page and keeps the HTML report as the
`unit-test-coverage` artifact.

The tests are built with AddressSanitizer and UndefinedBehaviorSanitizer,
so an out-of-bounds or freed memory access or undefined behaviour aborts
the test with a report. Leaks, misaligned accesses and calls through cast
function pointers are not checked. `-DPBL_TEST_SANITIZE=OFF` builds them
without, for a compiler lacking the sanitizer runtimes.

## Writing a test

A test is a C file named `test_<suite>.c` in a directory of a test root,
plus a `pbl_unit_test()` entry in that directory's `CMakeLists.txt`. A new
directory is added with `add_subdirectory()` in its parent's. The file
defines its tests with `PBL_TEST()`, which registers them with the test
runner:

```c
#include <pbl_test.h>

#include <pbl/crc/crc.h>

PBL_TEST_SETUP(crc32) {
  // optional: runs before each test
}

PBL_TEST_TEARDOWN(crc32) {
  // optional: runs after each test, even a failed one
}

PBL_TEST(crc32, empty) {
  pbl_test_assert_eq(pbl_crc32(0, NULL, 0), 0);
}
```

A test is a function named `test_<suite>__<name>`, which is also what
`__func__` gives, e.g. for the names of image fixtures. The tests of a
binary run in name order, so none should depend on another having run.

The framework, declared in `tests/unit/support/includes/pbl_test.h`,
offers:

- `pbl_test_assert(cond)` and `pbl_test_assert_msg(cond, fmt, ...)`
- `pbl_test_assert_eq()`, `_ne()`, `_lt()`, `_le()`, `_gt()`, `_ge()`:
  integer comparisons by value, whatever the types compared
- `pbl_test_assert_within()`, `pbl_test_assert_near()`: integer ranges
- `pbl_test_assert_ptr_eq()`, `pbl_test_assert_str_eq()`,
  `pbl_test_assert_mem_eq()`
- `pbl_test_assert_ok(expr)`: a call returned 0 or more
- `pbl_test_assert_panic(expr)`: an expression panics
- `pbl_test_fail(fmt, ...)`, and `pbl_test_fail_at()` for helpers that
  report their caller's location
- `pbl_test_check(cond)` and `pbl_test_check_msg()`: like the assertions,
  but the test goes on after a failure

A failing assertion ends the test. It may only fail from the thread running
the test: a failure from another one aborts the binary.

The `CMakeLists.txt` entry declares which product sources, fakes and test
files to compile:

```cmake
pbl_unit_test(test_crc32)
```

`pbl_crc32()` lives in `libcrc`, one of the static libraries
`pbl_unit_test()` always links along with `libutil` and the
stubs library (see below). A test or stub defining one of their functions,
weak or not, replaces the library copy, since the linker only pulls an
archive member for undefined symbols.
Code that is not part of the always-linked libraries — and any fakes from
the root's `fakes/` — is listed explicitly under `SOURCES`, as paths
relative to the repository root:

```cmake
pbl_unit_test(test_pfs
  MODULES pfs
  SOURCES
    subsys/logging/hexdump.c
    tests/unit/support/fakes/fake_rtc.c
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
substitutions and header overrides apply as if they were listed under
`SOURCES`.

`pbl_unit_test()` (defined in `tests/unit/pbl_test.cmake`) builds a test
binary and registers it with ctest. Its arguments:

- `SOURCE`: the test file, when it is not `<name>.c` next to the
  `CMakeLists.txt`
- `MODULES`: groups of sources declared with `pbl_test_module()`
- `SOURCES`: code under test plus any fakes from the root's `fakes/`
- `SUBSTITUTIONS`: `NAME=VALUE` pairs; `@NAME@` in the path of a source
  expands to `VALUE`
- `DEFINES`, `INCLUDES`, `LIBS`: extra compile defines, include paths and
  link libraries
- `OVERRIDES`: opt-in header override directories (see below)
- `DEPENDS`: targets to build first, for a test that needs a generated
  header
- `LABELS`: ctest labels besides its directory
- `COMPILE_OPTIONS`: extra compiler options, e.g. to leave a sanitizer
  check off for third-party code that a test builds
- options the root adds, e.g. `TEST_IMAGES` in the Pebble root: the test
  renders against the image fixtures

A source needed by several tests is compiled once and shared between them
whenever they agree on every compile flag, so adding a test that matches an
existing one costs a single translation unit.

## Fakes, stubs and header overrides

These mechanisms replace dependencies of the code under test:

Each root keeps its own in `support/`, e.g. `tests/unit/support/` for the
OS; a root's tests see them ahead of the OS's.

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
  replaces the default stub. List the fakes once and reset them in the
  suite's setup:

  ```c
  #include <fff.h>

  FAKE_VOID_FUNC(pbl_settings_close, struct pbl_settings_file *);
  FAKE_VALUE_FUNC(int, pbl_settings_open, struct pbl_settings_file *, const char *, int);

  #define FAKES(FAKE) FAKE(pbl_settings_close) FAKE(pbl_settings_open)

  PBL_TEST_SETUP(foo) {
    FAKES(RESET_FAKE);
    FFF_RESET_HISTORY();
  }
  ```

- **Header overrides** (`overrides/`): directories mirroring the
  source tree whose headers shadow the real ones on the include path.
  `overrides/default/` is always active for the root's tests; other
  directories are opted into per test with `OVERRIDES`. Read
  `tests/unit/support/overrides/README.md` and
  `tests/unit/support/overrides/default/README.md` before adding one — in particular, avoid adding to `default/`.

## Fuzzing syscalls

A test that links code defining syscalls with `PBL_SYSCALL()` can fuzz them:
`FUZZ` in its declaration also builds `<test>_fuzz`, the same sources and
test file with the syscalls registered for a fuzzer and the fuzzer as the
runner:

```cmake
pebble_unit_test(test_persist
  ...
  FUZZ
)
```

Each input is a run of syscalls made by one unprivileged caller, between the
setup and the teardown of the test's suite. The fuzzer picks the syscall,
then makes up each argument from its declared kind: values, with zero, small,
all-ones and pointer-like words among them, and for the pointer kinds,
pointers into the caller's memory, at its end, past it, into kernel memory,
null or anywhere, with lengths and strings to go with them. The syscall runs
as called from user code, so its argument checks run, and an argument failing
them ends the run as the caller is gone. The caller's memory is a heap block,
so that an access past it is a sanitizer error, and the kernel's a poisoned
one, so that touching it is one too.

An input fails on a sanitizer error, a panic or a failed assertion in a
setup or a syscall. A teardown checks what the tests left, so its failures
are not findings. The test's setup is where the caller's state comes from:
a test whose setup has no running process to make syscalls from is not
declared with `FUZZ`.

`pbl test` runs each fuzzer as a test, on a fixed set of inputs. `pbl test
--fuzz TEST` builds it with [libFuzzer](https://llvm.org/docs/LibFuzzer.html)
in `build-test-fuzz/` and fuzzes it, 60 seconds by default
(`--fuzz-time`); `--fuzz` may be repeated, and `--fuzz all` fuzzes every
test declared with `FUZZ` in turn, as CI does on every change. The other
arguments go to libFuzzer. It needs a clang with
its fuzzer runtime, `CC` naming another one than the default. The corpus
grows in `build-test-fuzz/corpus/TEST`, and failing inputs land in
`build-test-fuzz/artifacts/TEST`. Given files, it replays them instead:

```shell
pbl test --fuzz test_persist --fuzz-time 600
pbl test --fuzz test_persist build-test-fuzz/artifacts/test_persist/crash-…
```

## Broken tests

`pbl_test_broken()`, called by a root before it adds its tests, lists
tests that are not built. Their `pbl_unit_test()` declarations stay where they are, so what
the test needs is still on record when someone picks it back up.

(unit-test-roots)=

## Test roots

The unit test project is `tests/unit/CMakeLists.txt`. Its own tests, those of
the OS, see only the OS: its sources and headers, and the fakes, stubs and
overrides under `tests/unit/`. Every other test root, listed under `tests.unit`
in `pbl.yml` and given to CMake as `PBL_TEST_ROOTS`, is a directory whose
`CMakeLists.txt` extends what its own tests see, then adds its directories
of tests with `add_subdirectory()`. What a root sets stays with its tests,
as CMake scopes variables by directory:

- `PBL_TEST_INCLUDES_HEAD`, `PBL_TEST_INCLUDES_TAIL`: header directories
- `PBL_TEST_DEFINES`: preprocessor defines
- `PBL_TEST_STUB_DIRS`: directories of weak default stubs
- `PBL_TEST_OVERRIDE_DIRS`: where `OVERRIDES` are looked up
- `PBL_TEST_FIXTURE_DIR`: what `PBL_TEST_FIXTURE_PATH` points to
- `PBL_TEST_OPTIONS`: flags its tests may give `pbl_unit_test()`, each
  bringing `PBL_TEST_OPTION_<OPTION>_DEFINES`, `_DEPENDS` (targets to
  build first), `_LINK_DEPENDS` (files the link waits for) and `_FIXTURES`

`pebble/tests/unit/` is the Pebble application's root. Its tests see the
application's sources and headers, and render against the image fixtures
in `support/test_images/`. They are declared with `pebble_unit_test()`,
which takes `pbl_unit_test()`'s arguments and `PLATFORMS`, the SDK
platforms to build the test for (`emery`, `gabbro`, `flint`), each with
its Kconfig.platform symbols; without it, the test builds once for
`default`, emery with the platform-neutral fixtures. A test for a named
platform is `<name>_<platform>`, and `@PLATFORM@` and `@BITDEPTH@` in the
paths of its sources expand to that platform's.
`PBL_TEST_ROOTS`, set by `pbl test --root`, chooses whose tests are built.
The OS root's context and libraries are set up whether or not its own tests
are, as the other roots build on them. With `tests/unit` alone, the OS
tests build on their own, which is how to check that they do not depend on
the application.
