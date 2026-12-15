# Exporting a function

Exporting a function makes it callable from third-party apps. The function
lives in `pebble/apps/common/applib/`, and three things must change together; the firmware
build alone does not surface it to apps:

1. **Implement the applib wrapper and syscall** — add the function to the
   appropriate `pebble/apps/common/applib/.../<area>.c/.h`, declare the `sys_*` syscall in
   `pebble/include/pebble/syscalls.h`, and define it with `PBL_SYSCALL` (see
   [](#defining-the-syscall)) next to the implementation it wraps.
2. **Register the symbol** in
   `pebble/tools/generate_native_sdk/exported_symbols.json` under the matching
   group, with an `addedRevision` matching the new SDK revision.
3. **Bump the SDK revision** in
   `pebble/include/pebble/process_management/pebble_process_info.h`: increment
   `PROCESS_INFO_CURRENT_SDK_VERSION_MINOR` and add a comment line above the
   `#define` following the existing pattern, e.g. `// sdk.major:0x5
.minor:0x66 -- <description> (rev 105)`. The `rev` number in the comment
   must match `addedRevision` from step 2.

Forgetting steps 2 or 3 means the function compiles into the firmware but is
invisible to the app SDK build, so third-party apps can't link against it.

```{warning}
It is **not** possible to add publicly exposed functions to an already
released firmware/SDK combination. The generated `pebble.auto.c`
function-pointer table must be compiled into the firmware the SDK targets:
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

## `exported_symbols.json`

```json
{
  "revision": "<exported symbols revision number>",
  "version": "x.x",
  "files": ["<files to parse>"],
  "exports": ["<symbols to export>"]
}
```

Each exported symbol has a `type` of `function`, `define`, `type`,
`forward_struct`, or `group`:

```json
{
  "type": "function",
  "name": "<symbol name>",
  "sortName": "<sort order>",
  "addedRevision": "<revision number>"
}
```

A `group` nests further `exports` under a `name`. Functions support
additional flags (`internal`, `removed`, `deprecated`, `appOnly`,
`workerOnly`, `implName`, `skipDefinition`, `supersededRevision`) — see
existing entries and `pebble/tools/generate_native_sdk/exports.py` for
their meaning.

### Changing a function's signature

The jump table slot of an exported function can't change, since existing
apps call it. To give new apps a different signature, add the function
again under the same `name` with a new `addedRevision`, and mark the old
entry with `supersededRevision` set to that revision. Point the old
entry's `implName` at a firmware function that keeps the old behavior:

```json
{
  "type": "function",
  "name": "clock_to_timestamp",
  "implName": "clock_to_timestamp_time32",
  "addedRevision": "24",
  "supersededRevision": "121"
}, {
  "type": "function",
  "name": "clock_to_timestamp",
  "addedRevision": "121"
}
```

On platforms that reach the superseding revision, the old entry keeps its
slot and its shim symbol in `libpebble.a`, the plain name, but leaves the
headers, like a deprecated one. The new entry's shim symbol is
`<name>__rev<revision>`, and the header binds the plain name to it with an
asm label:

```c
time_t clock_to_timestamp(WeekDay day, int hour, int minute) __asm__("clock_to_timestamp__rev121");
```

The label follows the parameter list, so the firmware's declaration of the
new entry can't have anything after it, such as an attribute: put
attributes before the return type.

Apps built against an older SDK, and libraries prebuilt with one, keep
calling the plain name and the old slot; new code calls the new one. A
library built with the new SDK does not link against an older one.

Platforms frozen at an earlier revision keep the old entry, declared and
documented like its replacement, and drop the new one, so their headers
don't change.

That is only right for a signature that changes with the width of
`time_t`, which these platforms fix: their apps have a 32-bit one, so the
new declaration describes the old function there. Once `pbl_time32_t` is
read as `time_t`, and a type `Foo32` as `Foo`, the old entry's own
declaration must be its replacement's, and the generator fails otherwise.
Any other change, such as an argument added, takes a function of another
name.

Samsa, which runs apps in the native build, has a thunk for every slot.
It declares a superseded entry as `<name>__pre<revision>` from the
firmware's declaration of the function its `implName` names, which
`pebble.auto.json` carries, with the firmware's spellings of app types
replaced by those of `FIRMWARE_TYPES` in
`pebble/tools/samsa/generate_thunks.py`. A type only that declaration
takes, such as `AppGlanceSlice32`, has to be declared in its
`LEGACY_DECLS`, and a firmware spelling of a type that `pebble.h` names
otherwise in `FIRMWARE_TYPES`; the generator fails on a type it doesn't
know.

A function can be superseded again: each entry but the newest has the
`supersededRevision` of the next one. The generator fails if no function
of the same name is added at an entry's `supersededRevision`, if a
function is exported more than once otherwise, or if `supersededRevision`
is on anything but a public, non-deprecated function.

A `define` whose value depends on the platform cannot be copied from the
firmware, which only has the value of the platform it is built for, while the
header serves every platform of an ABI. It says how the header decides
instead, by the defines an app is built with:

- `selectedBy` names the define that picks the first of the macro's two
  arguments, as in `PBL_IF_COLOR_ELSE(if_true, if_false)` with `PBL_COLOR`.
  Without it the macro is its second argument.
- `sdkDefinition` is the lines to put in the header, a chain of
  `#if defined(...)`.
- `runtimeFeature`, with `selectedBy`, names the `PlatformFeature` a
  flexible binary asks the watch for when the define is not given
  ({doc}`platforms`).
- `rejectedBy` and `runtimeCall`, with `selectedBy`, are for a macro that
  one of two defines decides, as `PBL_ROUND` and `PBL_RECT` do
  `PBL_IF_ROUND_ELSE`: `rejectedBy` names the define that picks the second
  argument, and a binary built with neither evaluates `runtimeCall`.
  `PBL_COLOR` and `PBL_BW` decide `PBL_IF_COLOR_ELSE` the same way.

The generator fails if either gives the build's platform something else
than its firmware has. Headers of the frozen platforms keep the plain
definition.

Notes:

- Functions are sorted by `addedRevision`, then alphabetically (by `sortName`
  if present, else `name`) within a revision. This ordering is the ABI — it
  is why new functions must use a new revision: it guarantees new firmware
  stays backwards compatible with apps compiled against an older
  `libpebble.a`.
- `types` are emitted in the order listed; put typedefs after the typedefs
  they depend on (`includeAfter` is the escape hatch for ordering
  exceptions).
- The generator errors out on exports it cannot find in the parsed headers
  and on inconsistent revision numbers, but it does not verify that the
  resulting `pebble.h` compiles — review its output.
- The comment ledger above `PROCESS_INFO_CURRENT_SDK_VERSION_MINOR` is the
  only mapping between SDK revisions and version minors: no formula relates
  them (the minor once jumped `0x19` → `0x20` between revs 35 and 36, and a
  few minors and revs are skipped or doubled up). Treat the ledger as
  append-only history.
