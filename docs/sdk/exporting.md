# Exporting a function

Exporting a function makes it callable from third-party apps. The function
lives in `pebble/apps/common/applib/`, and three things must change together; the firmware
build alone does not surface it to apps:

1. **Implement the applib wrapper and syscall** — add the function to the
   appropriate `pebble/apps/common/applib/.../<area>.c/.h`, declare the `sys_*` syscall in
   `pebble/include/pebble/syscalls.h`, and define it with `PBL_SYSCALL` (see
   [](#defining-the-syscall)) next to the implementation it wraps.
2. **Declare it in the SDK**: add the prototype, with its documentation, to
   the public header of its area, `pebble/sdk/include/pebble/api/<area>.h`
   (see [](#the-sdk-headers)), and give it the next slot at the end of
   `pebble/sdk/exports.tbl`, with the new SDK revision.
3. **Bump the SDK revision** in
   `pebble/include/pebble/process_management/pebble_process_info.h`: increment
   `PROCESS_INFO_CURRENT_SDK_VERSION_MINOR` and add a comment line above the
   `#define` following the existing pattern, e.g. `// sdk.major:0x5
.minor:0x66 -- <description> (rev 105)`. The `rev` number in the comment
   must match the revision of its slot from step 2.

Forgetting steps 2 or 3 means the function compiles into the firmware but is
invisible to the app SDK build, so third-party apps can't link against it.

```{warning}
It is **not** possible to add publicly exposed functions to an already
released firmware/SDK combination. The `pebble.auto.c`
function-pointer table generated from `exports.tbl` must be compiled into the
firmware the SDK targets:
an app built against a newer SDK calls a trampoline that indexes past the
end of an older firmware's table and crashes. New exports always ship as a
new firmware plus a new SDK build.
```

(defining-the-syscall)=

## Defining the syscall

`PBL_SYSCALL` (`include/pbl/kernel/syscall.h`) takes the kind of each
argument, and checks the arguments before the body runs. An argument that
fails its check terminates the app:

```c
PBL_SYSCALL(int, persist_read_data, (VAL, const uint32_t, key),
            (OUT_BUF, void *, buffer, buffer_size), (VAL, const size_t, buffer_size)) {
  // buffer is known to lie in the caller's memory here
}
```

| Kind | Check |
|---|---|
| `VAL` | none, passed through |
| `IN`, `IN_OPT` | copied in; the body gets a kernel copy |
| `OUT`, `OUT_OPT`, `INOUT`, `INOUT_OPT` | copied in, then back out after the body returns |
| `IN_BUF`, `OUT_BUF` | `[ptr, ptr + len)` in the caller's memory; not copied |
| `IN_ARRAY`, `OUT_ARRAY` | `count` elements in the caller's memory; not copied |
| `STR`, `STRN` | NUL-terminated within the caller's memory (`STRN`: at most `max` characters); not copied |

A syscall that never returns uses `PBL_SYSCALL_NORETURN(name, args...)`.
`_OPT` kinds accept `nullptr`. Copied arguments are capped at
`PBL_SYSCALL_COPY_MAX` bytes, since they live on the syscall stack.
Privileged callers skip all checks and get the pointers they passed. Checks
no kind covers, such as whether a session belongs to the caller, go in the
body, which gets `bool from_user`: true for a checked call from unprivileged
code.

The body only does this boundary work, then calls a kernel function of the
module, which kernel code may also call directly. The kernel function keeps
the logic and the state, and never takes `from_user`: it reports misuse, for
example with an error code, and the body fails an unprivileged caller with
`pbl_syscall_fail()`.

(the-sdk-headers)=

## The SDK headers

`pebble/sdk/include/` is what apps get: `pebble.h` and `pebble_worker.h`
include one public header per area of the API, `pebble/api/<area>.h`, in
the order of the documentation. The firmware header of the module includes
the same public header, `#include <pebble/api/<area>.h>`, so each
declaration is written once, and a change to it is a change to the SDK. A
new area header is included by `pebble.h`, and by `pebble_worker.h` if
workers see it.

The public headers include the C library and each other, nothing of the
firmware. They may use the `pbl/kernel/compiler.h` macros that alias an
attribute or forward their arguments to a builtin, which the SDK build
rewrites into their GCC spellings.

Some declarations the SDK states differently than the firmware does: it
names them differently, it documents less, or the declaration depends on
the platform. Those go in a
`#if defined(PBL_SDK_HEADERS)` block of the public header, which only
`pebble.h` and `pebble_worker.h` define, and the firmware keeps its own
declaration. So does whatever depends on one of them.

A define whose value depends on the platform is the main case: the
firmware has the value of the platform it is built for, while the header
serves every platform of an ABI. The header decides by the defines an app
is built with instead, `PBL_COLOR`, `PBL_ROUND`, `PBL_MICROPHONE` and so
on, as `PBL_IF_COLOR_ELSE()` does. A flexible binary ({doc}`platforms`) is
given no define for what it runs on either way, and asks the watch:
`platform_display_is_color()`, `platform_display_is_round()` or
`platform_has_feature()`.

## `exports.tbl`

`pebble/sdk/exports.tbl` is the jump table apps call the firmware through,
one line per slot:

```
<slot> <revision> <abi> <name> [<firmware function>]
```

The slot order is the ABI: an app built against an older SDK calls slot
`n` of any newer firmware, so a slot never moves and is never reused, and a
new function takes a new line at the end. The `abi` column says who sees
the function in the headers: `common` (apps and workers), `app`, `worker`,
`undeclared` (the C library declares it), `deprecated` (only binaries built
against an older SDK call it), `superseded` (a later slot of the same name
replaces it, see below) or `removed` (its slot is empty). The firmware
function is the one the slot points at when it is not the function of
that name.

The SDK build generates `libpebble.a`, `pebble.auto.c` and the
`PBL_API_EXISTS()` headers from the table. It fails if a slot is out of
order, a revision goes back or a function has two slots without one
superseding the other, and if the headers declare a function the table
does not have for them, miss one it has, or bind one to another symbol
than its slot's.

### Changing a function's signature

The slot of an exported function can't change, since existing apps call
it. To give new apps a different signature, give the function a new slot
under the same name, at the new revision, and mark the old slot
`superseded`. Point the old slot at a firmware function that keeps the
old behavior:

```
351  24   superseded  clock_to_timestamp     clock_to_timestamp_time32
...
701  121  common      clock_to_timestamp
```

The old slot keeps its shim symbol in `libpebble.a`, the plain name, but
leaves the headers, like a deprecated one. The new slot's shim symbol is
`<name>__rev<revision>`, and the declaration binds the plain name to it
with `PBL_SDK_SYMBOL()`, an asm label that the firmware's build of the
header leaves out:

```c
time_t clock_to_timestamp(WeekDay day, int hour, int minute)
    PBL_SDK_SYMBOL(clock_to_timestamp, 121);
```

The label follows the parameter list, so the declaration can't have
anything after it, such as an attribute: put attributes before the return
type.

Apps built against an older SDK, and libraries prebuilt with one, keep
calling the plain name and the old slot; new code calls the new one. A
library built with the new SDK does not link against an older one.
Frozen platforms keep the headers and `libpebble.a` they were frozen
with, and so the old slot.

Samsa, which runs apps in the native build, has a thunk for every slot.
It declares a superseded slot as `<name>__pre<revision>`, like the slot
that replaced it, but with the `time_t` of the apps built before, 32 bits
wide, and a type `Foo` that holds one as `Foo32`, which `LEGACY_DECLS` in
`pebble/tools/samsa/generate_thunks.py` declares. That is only right for
a signature that changes with the width of `time_t`: any other change,
such as an argument added, takes a function of another name.

A function can be superseded again: each slot of a name but the newest is
superseded by the next one.

Notes:

- The comment ledger above `PROCESS_INFO_CURRENT_SDK_VERSION_MINOR` is the
  only mapping between SDK revisions and version minors: no formula relates
  them (the minor once jumped `0x19` → `0x20` between revs 35 and 36, and a
  few minors and revs are skipped or doubled up). Treat the ledger as
  append-only history.
