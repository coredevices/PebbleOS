# `pbl modules`

Show and fetch the modules of the workspace: the repositories it is made
of besides the one `pbl` is run from.

```shell
pbl modules status
pbl modules update
pbl modules update lvgl mbedtls
```

## The workspace and its manifest

A workspace is a repository with a `pbl.yml`: PebbleOS itself, or an
application built on it ({ref}`below <pbl-application-workspace>`). That
file is its manifest. Under `manifest`, it lists the modules:

```yaml
manifest:
  modules:
    - name: mbedtls
      url: https://github.com/Mbed-TLS/mbedtls
      revision: 068ff080b369adfac81509f9b57b2afabaf82dc5
```

Every module is checked out in a directory of its name, all of them in one
directory of the workspace that Git ignores, `deps/`.

The revision is a full commit hash, which pins the module: the workspace
then builds the same code wherever and whenever it is built. While a change
to a module is being worked out, it can also be a ref of the repository
instead; see below.

Unlike in other tools built around a manifest, the modules are not all
fetched up front: a module is fetched when a build needs it.

## A build selects its modules

Module `foo` has a Kconfig symbol, `MODULE_FOO`, defined in `modules/Kconfig`.
It has no prompt and means one thing: the sources of the module are
needed. What builds from the module selects it, under whatever name suits
it:

```kconfig
config MBEDTLS
    bool "mbedTLS"
    select MODULE_MBEDTLS
```

The configuration of a build therefore tells which modules it needs, and no
module has to be fetched by hand: when it is configured, once Kconfig has
run, the build fetches the selected modules that are missing, and moves
the ones that are not at their revision, before anything is built from
them. A build that does not select a module never fetches it.

A module brings no Kconfig of its own: what is selected cannot depend on
what is fetched. The options of a module are kept in PebbleOS, with the
rest of what builds it.

All of this is the build's own doing: CMake runs `tools/modules.py`, the
tool of PebbleOS that reads the manifest and fetches, right after Kconfig.
It works the same with `pbl` or with CMake alone. A change of the manifest,
for example on switching branches, configures the build again and is
followed. The CMake files reach a module as `${PBL_MODULES_DIR}/<name>`.

`pbl modules` runs that same tool on the workspace, for what is done
outside of a build.

The unit tests are not configured with Kconfig:
`tests/unit/CMakeLists.txt` names the modules they build from.

## Actions

`status` lists every module with its revision and its state:

| State | Meaning |
| --- | --- |
| `ok` | Checked out at its revision. |
| `missing` | Not checked out. |
| `outdated` | Checked out at another commit, with no work in it. |
| `local` | Checked out at another commit, and holding local work. |

`modified` is added when the checkout has uncommitted changes. `--json`
prints the same as JSON.

`update` checks modules out at their revisions: the named ones, or, with no
name, the ones already checked out. `--all` fetches every module of the
manifest, which is what to do before working offline. A revision that is a
ref is looked up again.

## Working on a module

A module's checkout is a Git repository like any other, with `origin` set
to the manifest's URL. It holds only the commit of its revision;
`git fetch --unshallow origin` brings the history in.

Builds use the checkout as it is, so a change to a module is tried by
editing it and building. Work is never discarded: a checkout with
uncommitted changes, or on a branch, is local work, and is not moved
whatever the manifest says. Builds warn when such a checkout is not at its
revision. Only a checkout with nothing of its own, on a detached commit and
with no uncommitted change, follows the manifest.

So, to work on a fix:

```shell
cd deps/nimble
git switch -c my-fix
# edit, pbl build, commit, push...
```

`pbl modules update --force nimble` puts the module back at its revision,
discarding uncommitted changes; the branch stays in the checkout.

## Moving a module to another revision

Change the module's `revision` in the manifest, along with its entry in
`modules/sbom.yml` ({doc}`../modules/sbom`).

The new commit has to be in the module's repository first. Until it is
merged there, the revision can name where it is proposed instead, as any
ref of the repository: a pull request, a branch or a tag.

```yaml
    - name: nimble
      url: https://github.com/coredevices/mynewt-nimble
      revision: pull/12/head
```

Such a revision is not pinned. It is looked up when the module is first
fetched, and again by `pbl modules update nimble`; builds do not look. A
pull request with one is held back from merging until the revision is a
commit of the repository's default branch.

## Adding a module

1. Add its entry to the manifest.
2. Define `MODULE_<NAME>` in `modules/Kconfig`, and select it from what
   builds from the module: usually an option of the module's own, defined in
   `modules/<name>/Kconfig`.
3. Build it from `modules/<name>/CMakeLists.txt`, added to
   `modules/CMakeLists.txt` under that option, with its files taken from
   `${PBL_MODULES_DIR}/<name>`.
4. Describe it in `modules/sbom.yml`.

(pbl-application-workspace)=

## The workspace of an application

An application kept in a repository of its own is a workspace too. Its
manifest lists PebbleOS as a module, `pebbleos`, at the revision the
application is built against, and the modules it adds for its own use:

```yaml
manifest:
  modules:
    - name: pebbleos
      url: https://github.com/coredevices/pebbleos
      revision: 8aba22b53ca22361aa46590fa7e9fe38622c7f72

    - name: jsmn
      url: https://github.com/zserge/jsmn
      revision: 25647e692c7906b96ffd2b05ca54c097948e879c
```

The modules of the workspace are then the ones of that PebbleOS, at the
revisions its manifest names, and the application's, which win over the
ones of PebbleOS of the same name. They are all checked out in the
application's `deps/`, PebbleOS among them.

`pbl` is installed on its own, as nothing of PebbleOS is there yet:

```shell
pip install "git+https://github.com/coredevices/pebbleos#subdirectory=tools/libs/pbl-cli"
```

PebbleOS is the one module `pbl` fetches itself, into `deps/pebbleos`, the
first time it is run from the application's repository. From then on it
works as it does in PebbleOS, with the commands, the tools and the build
system of that checkout: `pbl configure --board BOARD` builds the
application when no other is named, and the build fetches the modules its
configuration selects, PebbleOS's and the application's alike. PebbleOS
itself is moved to another revision like any module: change it in the
manifest, then `pbl modules update pebbleos`.

The application's `Kconfig` defines the `MODULE_<NAME>` symbol of each
module it adds, and its `CMakeLists.txt` builds from
`${PBL_MODULES_DIR}/<name>`.

## The cache

The objects of every module are kept once per user, in
`~/.cache/pbl/modules` (`$XDG_CACHE_HOME` is honored, and
`PBL_MODULE_CACHE` names another directory). Checkouts borrow their objects
from it, so a second workspace, or a Git worktree, downloads nothing it
already has. Deleting the cache breaks the checkouts that borrow from it:
delete them too, and the next build fetches them again.

## Options

```{pbl-command} modules
```
