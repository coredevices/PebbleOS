# Samples

A sample is a small {doc}`application <../development/build_system/applications>`
that shows one part of PebbleOS in use: a kernel object, a subsystem, a
driver class. They live in `samples/`, and are meant to be read, run and
copied from.

```{toctree}
:maxdepth: 2

kernel/index.md
subsys/index.md
drivers/index.md
lib/index.md
third_party/index.md
rust/index.md
benchmarks/index.md
```

`samples/hello_world` is the smallest one, described in
{doc}`../development/build_system/applications`.

## Running one

A sample is configured, built and run as any application:

```shell
pbl configure --board qemu_pebble/m33 samples/kernel/work
pbl build
pbl run
```

What it prints goes to the console ({doc}`../pbl/console`).

{doc}`../pbl/samples` does all of it at once, without a window, and checks
the output:

```shell
pbl samples samples/kernel/work
```

```text
PASS  kernel/work (3.6 s)
qemu_pebble/m33: 1 passed
```

## Samples are tests

Every sample states what it prints in its `sample.yml`, and CI runs them all
on the emulator, so a sample that stops building or printing what its page
shows fails a pull request.

```yaml
description: A heap over a buffer of its own, its usage and what fragmentation does to it
expect:
  - 'heap: empty: 0 used, \d+ free, largest free block \d+'
  - 'heap: 200 bytes from a fragmented heap: refused'
  - 'Sample done'
```

Single quotes keep YAML from reading the backslashes.

| Key | Meaning |
| --- | --- |
| `description` | One line on what the sample shows, as listed by `pbl samples --list` |
| `expect` | Regular expressions the console has to match, each on a later line than the one before; other lines may come in between, but not a second boot, so a sample that panics fails. Its page shows them as its output |
| `timeout` | Seconds the sample gets to print them (default: 10) |
| `boards` | The boards the sample is for, when it needs hardware not all have (default: every board) |
| `skip` | The boards the sample is not for, when few lack what it needs |
| `roles` | The roles the sample uses, as in `roles.yml`: it is skipped on boards that give one of them no device, counting its own `roles.yml` and `boards/<board>.roles.yml` |
| `addons` | The add-ons plugged into the board, from `boards/addons`: their devices and roles count for it. A list for every board, or a mapping of board names to lists |
| `integration` | The boards that cover the sample, e.g. one per SoC family or per driver it exercises, with the revision of boards that have revisions, as `obelix@pvt`: `pbl samples --integration`, which CI runs, builds and runs it on each of those, and stops at a sample that names none. Name one board per SoC the sample covers; only `hello_world`, the smoke test, names every board, as `*`. A pattern names every board, revision, core and variant that matches it, leaving out those the sample is not for or that lack its roles |
| `build_only` | Whether `pbl samples --integration` only builds the sample, when running it takes long and its code is checked well enough elsewhere (default: false) |

The entries of `boards`, `skip` and `integration` can be shell patterns, such as `nrf*` or `*`.

## Writing a sample

```text
samples/<area>/<name>/
  CMakeLists.txt
  sample.yml
  prj.conf           what it enables, at least the console and its stdout
  boards/<board>.conf
  src/main.c
```

- **One subject.** A sample shows one API, in the way it is meant to be
  used, in about a hundred lines. What needs two belongs in two samples.
- **It ends, and says so.** A sample prints what it does as it goes and
  finishes with `Sample done`, the last line of `expect`.
- **The same output every time.** `expect` only names lines whose order the
  code guarantees, by priorities or by waiting on each other, never by how
  long something happens to take: the emulator's clock can run late and then
  catch up, so two sleeps that end close to each other may end together.
- **Code to copy.** Errors are checked and returned as in the rest of the
  tree, and printed to `stderr` before `main()` returns one, so a failing
  run says why.
  What threads share is guarded, even a counter: threads of equal priority
  are time-sliced. Nothing is specific to a board: what differs between
  boards goes in `boards/<board>.conf`.
- **A page here.** `docs/samples/<area>/<name>.md` says what the sample
  shows, and the `pebbleos-sample` directive adds the rest from the sample
  itself, so the page cannot drift from it: how to run it, the boards it is
  for, the sources named in `:sources:` and, with `:output:`, its `expect`.

````markdown
# Mutexes

This sample has two threads add to a balance in two steps...

```{pebbleos-sample}
:path: samples/kernel/mutex
:sources: src/main.c
:output:
```
````
