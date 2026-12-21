# Static analysis

Any build can be analyzed with [clang-tidy](https://clang.llvm.org/extra/clang-tidy/)
and [cppcheck](https://cppcheck.sourceforge.io). `pip install -r
requirements.txt` installs the clang-tidy version the checks are tuned for;
cppcheck comes from the host (`brew install cppcheck`, `apt install
cppcheck`). Three targets run them on the sources of the build directory,
with the flags each one was compiled with:

```shell
pbl build clang-tidy
pbl build cppcheck
pbl build misra
```

`clang-tidy` and `cppcheck` look for bugs in every source of the build
outside `third_party/`. `misra` checks the kernel, `kernel/` and
`include/pbl/kernel/`, against MISRA C:2012 with both tools; the host
build has no such target. The targets build the firmware first, so that
generated headers exist, print their findings in the compiler's format
and fail when there are any. The full reports stay in `analysis/` in the
build directory.

clang-tidy parses the sources of a build made with GCC as clang would
for the same target, with the C library headers of the toolchain. Only
the configuration of the build is analyzed: code that its Kconfig options
leave out is not, so a change to such code is best checked on a build that
has it.

## Checks and rules

`tools/analysis/` holds what each tool checks:

- `clang-tidy.yaml` and `clang-tidy-misra.yaml` list the clang-tidy checks
  of the `clang-tidy` and `misra` targets, the latter each with the MISRA
  rule it approximates.
- `cppcheck.txt` lists the cppcheck checks no target applies, and
  `cppcheck-misra.txt` the MISRA rules the kernel does not follow, each
  with the reason.

The kernel is C23, which MISRA C:2012 predates, so cppcheck leaves out a
few rules because it misreads C23 code rather than because the code breaks
them; clang-tidy checks some of those instead. Other rules are advisory
ones the kernel's style departs from, such as returning early on errors,
or deviations inherent to a kernel, such as treating addresses as
integers.

A false positive is suppressed where it is reported, with the check named:

```c
// cppcheck-suppress misra-c2012-10.4
// NOLINTNEXTLINE(bugprone-macro-parentheses)
```
