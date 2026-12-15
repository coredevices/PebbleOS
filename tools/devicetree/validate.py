#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Check our bindings and devicetrees against the upstream bindings and our own.

Bindings are checked as upstream checks its own: against the meta-schema, and their examples
against the processed schema. Trees are checked from compiled blobs, or compiled from every board
tree. Needs dtschema, dtc and a C preprocessor. The tools
report problems of the upstream bindings too and exit 0 on findings, so only lines about our
files count. The upstream bindings and headers come from the devicetree module,
with the patches in modules/devicetree/patches applied, which extend upstream bindings in
place.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dtmap
import fdt
import yaml

# Those upstream gives dtc for binding examples
EXAMPLE_DTC_FLAGS = (
    "-Wno-avoid_unnecessary_addr_size",
    "-Wno-graph_child_address",
    "-Wno-interrupt_provider",
    "-Wno-unique_unit_address",
    "-Wunique_unit_address_if_enabled",
)


def merged_vendor_prefixes(upstream, extra, outdir):
    """The upstream registry plus the prefixes it lacks, shadowing it (the first $id wins)."""
    lines = (upstream / "vendor-prefixes.yaml").read_text().splitlines(keepends=True)
    entries = []
    for line in extra.read_text().splitlines():
        if line.strip() and not line.startswith("#"):
            prefix, description = line.split("\t", 1)
            if any(f'"^{prefix},.*"' in existing for existing in lines):
                sys.exit(f"validate: upstream has '{prefix}' now: drop it from {extra}")
            entries += [f'  "^{prefix},.*":\n', f"    description: {description}\n"]
    anchor = next(
        i for i, line in enumerate(lines) if line.startswith("patternProperties:")
    )
    lines[anchor + 1 : anchor + 1] = entries
    out = outdir / "vendor-prefixes.yaml"
    out.write_text("".join(lines))
    return out


def our_bindings(ours):
    return [p for p in ours.rglob("*.yaml") if p.is_file()]


def our_compatibles(ours):
    found = set()
    for path in our_bindings(ours):
        found |= set(
            re.findall(
                r"(?:const:|-)\s+([a-z0-9-]+,[a-z0-9.,+-]+)\s*$",
                path.read_text(),
                re.MULTILINE,
            )
        )
    return found


PATCH_TYPES = ("temporary", "permanent")
PATCH_STATUSES = ("not-submitted", "submitted", "applied", "merged")
PATCH_KEYS = {
    "temporary": {"type", "status", "link", "note"},
    "permanent": {"type", "reason", "note"},
}


def check_patch_index(patches_dir):
    """Every patch classified in patches.yaml, and nothing else: a temporary one by how far it got
    upstream, with the link to its submission once submitted, a permanent one with why upstream
    will never take it."""
    index = patches_dir / "patches.yaml"
    entries = (yaml.safe_load(index.read_text()) if index.exists() else None) or {}
    patches = {p.name for p in patches_dir.glob("*.patch")}
    errors = [f"{p}: not in {index.name}" for p in sorted(patches - set(entries))]
    errors += [f"{p}: no such patch" for p in sorted(set(entries) - patches)]
    for name, entry in sorted(entries.items()):
        entry = entry or {}
        kind = entry.get("type")
        if kind not in PATCH_TYPES:
            errors.append(f"{name}: type is one of {', '.join(PATCH_TYPES)}")
            continue
        unknown = set(entry) - PATCH_KEYS[kind]
        if unknown:
            errors.append(f"{name}: no {', '.join(sorted(unknown))} for a {kind} patch")
        if kind == "permanent":
            if not entry.get("reason"):
                errors.append(f"{name}: a permanent patch gives its reason")
            continue
        status = entry.get("status")
        if status not in PATCH_STATUSES:
            errors.append(f"{name}: status is one of {', '.join(PATCH_STATUSES)}")
        elif status == "not-submitted" and "link" in entry:
            errors.append(f"{name}: a patch not submitted has no link")
        elif status != "not-submitted" and not str(entry.get("link", "")).startswith(
            "https://"
        ):
            errors.append(f"{name}: a {status} patch links to its submission")
    if errors:
        sys.exit(f"validate: {index}:\n  " + "\n  ".join(errors))


def patch_targets(patch):
    """The upstream bindings a patch is for, as its diff names them. A patch is a mail as git
    format-patch writes it, with the message it was or is to be submitted with."""
    text = patch.read_text()
    if not re.search(r"^Subject: ", text, re.MULTILINE):
        sys.exit(f"validate: {patch} has no message: write it as git format-patch does")
    names = sorted(set(re.findall(r"^\+\+\+ b/(\S+)", text, re.MULTILINE)))
    if not names:
        sys.exit(f"validate: {patch} patches nothing")
    return [Path(n) for n in names]


def apply_patches(tree, patches_dir):
    """Our patches to upstream bindings, applied to the copy in the order of their names: one that
    no longer applies needs a rebase, one upstream took needs dropping."""
    check_patch_index(patches_dir)
    patched = []
    for patch in sorted(patches_dir.glob("*.patch")):
        targets = patch_targets(patch)
        name = patch.name
        check = run(["git", "apply", "--check", "-p1", str(patch)], cwd=tree)
        if check.returncode != 0:
            taken = run(
                ["git", "apply", "--check", "--reverse", "-p1", str(patch)], cwd=tree
            )
            if taken.returncode == 0:
                sys.exit(f"validate: upstream has {name} now: drop it")
            sys.exit(f"validate: {name} no longer applies:\n{check.stderr.strip()}")
        run(["git", "apply", "-p1", str(patch)], cwd=tree)
        patched += [t for t in targets if t not in patched]
    return patched


def upstream_copy(upstream, patches_dir, ours, tmp):
    """Upstream, with our patches applied, without the trivial devices we have a binding for, as
    upstream does when one gains properties, and without the bindings ours replace, at the same
    path."""
    tree = tmp / "upstream"
    shutil.copytree(upstream, tree, symlinks=True)
    for rel in apply_patches(tree, patches_dir):
        if (ours / rel).exists():
            sys.exit(f"validate: {rel} is both patched and a binding of ours")
    for path in our_bindings(ours):
        (tree / path.relative_to(ours)).unlink(missing_ok=True)
    trivial = tree / "trivial-devices.yaml"
    compatibles = our_compatibles(ours)
    lines = trivial.read_text().splitlines(keepends=True)
    kept = [
        line
        for line in lines
        if not (
            line.strip().startswith("- ") and line.strip()[2:].strip() in compatibles
        )
    ]
    trivial.write_text("".join(kept))
    return tree


def run(cmd, **kwargs):
    return subprocess.run(cmd, capture_output=True, text=True, check=False, **kwargs)


def ours_only(output, names):
    return [line for line in output.splitlines() if any(n in line for n in names)]


def make_schema(args, ours, prefixes, tmp):
    schema = tmp / "schema.json"
    with open(schema, "w") as out:
        result = subprocess.run(
            [args.dt_mk_schema, "-j", str(prefixes), str(ours), str(args.upstream)],
            stdout=out,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
    errors = ours_only(result.stderr, [str(ours)])
    if result.returncode != 0 or errors:
        sys.exit("validate: dt-mk-schema failed:\n" + "\n".join(errors))
    return schema


def check_bindings(args, ours, files, schema, tmp):
    """Check bindings with the meta-schema, from a copy of upstream they are merged into, as
    references only resolve within one tree, then their examples against the schema."""
    tree = tmp / "bindings"
    shutil.copytree(args.upstream, tree, symlinks=True)
    shutil.copytree(ours, tree, dirs_exist_ok=True)
    rels = [Path(path).resolve().relative_to(ours) for path in files]
    copies = {str(tree / rel): str(rel) for rel in rels}

    def report(lines, names):
        for line in lines:
            for name, rel in names.items():
                line = line.replace(name, rel)
            print(line)

    findings = ours_only(
        run([args.dt_doc_validate, "-u", str(tree), *copies]).stderr, list(copies)
    )
    report(findings, copies)
    failed = bool(findings)

    includes = [args.root / "include", *args.include]
    dtbs = {}
    for rel in rels:
        example = run([args.dt_extract_example, str(ours / rel)])
        base = tmp / "examples" / rel.with_suffix("")
        base.parent.mkdir(parents=True, exist_ok=True)
        pre = run(
            [
                args.cc,
                "-E",
                "-nostdinc",
                "-undef",
                "-D__DTS__",
                "-x",
                "assembler-with-cpp",
                "-P",
                *[f for d in includes for f in ("-I", str(d))],
                "-",
            ],
            input=example.stdout,
        )
        dtb = base.with_suffix(".dtb")
        dtc = run(
            ["dtc", "-@", *EXAMPLE_DTC_FLAGS, "-I", "dts", "-O", "dtb", "-o", str(dtb)],
            input=pre.stdout,
        )
        errors = [r.stderr.strip() for r in (example, pre, dtc) if r.stderr.strip()]
        if example.returncode or pre.returncode or dtc.returncode or errors:
            failed = True
            print(f"{rel}: examples: " + "\n".join(errors))
            continue
        dtbs[str(dtb)] = f"{rel} (examples)"

    if dtbs:
        result = run([args.dt_validate, "-m", "-s", str(schema), *dtbs])
        findings = ours_only(result.stdout + result.stderr, list(dtbs))
        report(findings, dtbs)
        failed |= result.returncode != 0 or bool(findings)
    return failed


def check_patched(args):
    """The upstream bindings our patches patch, against the meta-schema."""
    files = sorted(
        {
            str(args.upstream / t)
            for p in args.patches.glob("*.patch")
            for t in patch_targets(p)
        }
    )
    if not files:
        return False
    findings = ours_only(
        run([args.dt_doc_validate, "-u", str(args.upstream), *files]).stderr, files
    )
    for line in findings:
        print(line.replace(str(args.upstream) + "/", "patched: "))
    return bool(findings)


def check_dtbs(args, dtbs, schema):
    if not dtbs:
        return False
    result = run([args.dt_validate, "-m", "-s", str(schema), *map(str, dtbs)])
    output = result.stdout + result.stderr
    findings = ours_only(output, list(map(str, dtbs)))
    if result.returncode != 0 or findings:
        print("\n".join(findings) or output)
        return True
    return False


def with_application(args, ours, tmp):
    """Our bindings, vendor prefixes and patches with the ones of the other repositories of the
    workspace added, as copies: what an application brings is checked along with what it builds
    on. Two repositories cannot bring the same binding or a patch of the same name."""
    merged = tmp / "ours"
    shutil.copytree(ours, merged)
    patches = tmp / "patches"
    shutil.copytree(args.patches, patches)
    index = yaml.safe_load((patches / "patches.yaml").read_text()) or {}
    for provider in dtmap.provides.providers(args.root, args.app)[1:]:
        for theirs in provider.bindings:
            for path in sorted(theirs.rglob("*")) if theirs.is_dir() else []:
                rel = path.relative_to(theirs)
                if path.is_dir():
                    (merged / rel).mkdir(parents=True, exist_ok=True)
                elif rel == Path("vendor-prefixes.txt"):
                    with open(merged / rel, "a") as f:
                        f.write(path.read_text())
                elif (merged / rel).exists():
                    sys.exit(f"validate: {path} is a binding of another repository too")
                else:
                    shutil.copy(path, merged / rel)
        for theirs in provider.binding_patches:
            if not theirs.is_dir():
                continue
            check_patch_index(theirs)
            for patch in sorted(theirs.glob("*.patch")):
                if (patches / patch.name).exists():
                    sys.exit(f"validate: {patch} has the name of another patch")
                shutil.copy(patch, patches / patch.name)
            index.update(yaml.safe_load((theirs / "patches.yaml").read_text()) or {})
    (patches / "patches.yaml").write_text(yaml.safe_dump(index))
    return merged, patches


def moved_binding(path, args, ours, merged):
    """Where the copy of a binding to check is."""
    path = Path(path).resolve()
    bases = [ours.resolve()]
    for provider in dtmap.provides.providers(args.root, args.app)[1:]:
        bases += provider.bindings
    for base in bases:
        if base in path.parents:
            return str(merged / path.relative_to(base))
    sys.exit(f"validate: {path} is not a binding of the workspace")


def compile_trees(args, tmp):
    """Every board tree, compiled as the build does, then with each add-on that fits it."""
    root = args.root
    include_dirs = dtmap.dts_include_dirs(root, args.app)
    addons = dtmap.available_addons(root)
    dtbs = []
    trees = []
    for boards in dtmap.provides.collect(root, args.app, "boards"):
        trees += sorted(boards.glob("*/*.dts"))
    for dts in trees:
        board = dts.parent.name
        try:
            outdir = tmp / "trees" / dts.stem
            dtb, _ = dtmap.compile_dts(dts, args.cc, include_dirs, outdir)
            fitting = [
                addon
                for addon in addons
                if not dtmap.missing_connectors(fdt.load(dtb), root, [addon])
            ]
            named = outdir / f"{dts.stem}.dtb"
            Path(dtb).rename(named)
            dtbs.append(named)
            for addon in fitting:
                overlays = dtmap.addon_overlays(root, board, [addon])
                outdir = tmp / "trees" / f"{dts.stem}+{addon}"
                dtb, _ = dtmap.compile_dts(
                    dts,
                    args.cc,
                    include_dirs,
                    outdir,
                    [p for p in overlays if p.exists()],
                )
                named = outdir / f"{dts.stem}+{addon}.dtb"
                Path(dtb).rename(named)
                dtbs.append(named)
        except dtmap.DtError as e:
            sys.exit(f"validate: {e}")
    return dtbs


def main():
    root = Path(__file__).resolve().parents[2]
    upstream = Path(os.environ.get("PBL_MODULES_DIR") or root / "deps") / "devicetree"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--upstream-bindings", type=Path, default=upstream / "Bindings")
    parser.add_argument(
        "--patches",
        type=Path,
        default=root / "modules" / "devicetree" / "patches",
        help="our patches to the upstream bindings",
    )
    parser.add_argument(
        "--include",
        type=Path,
        action="append",
        default=[upstream / "include"],
        help="more include directories for binding examples",
    )
    parser.add_argument(
        "--app",
        type=Path,
        help="an application in a workspace of its own: the bindings, the "
        "patches to the upstream ones, the boards and the headers its "
        "repositories bring are checked too",
    )
    parser.add_argument("--cc", default="cc", help="C compiler, to preprocess trees")
    parser.add_argument("--dt-mk-schema", default="dt-mk-schema")
    parser.add_argument("--dt-validate", default="dt-validate")
    parser.add_argument("--dt-doc-validate", default="dt-doc-validate")
    parser.add_argument("--dt-extract-example", default="dt-extract-example")
    parser.add_argument(
        "--bindings",
        nargs="+",
        default=[],
        metavar="YAML",
        help="our bindings to check",
    )
    parser.add_argument(
        "--all-trees", action="store_true", help="compile and check every board tree"
    )
    parser.add_argument("dtb", nargs="*", help="compiled trees to check")
    args = parser.parse_args()
    args.root = root
    args.upstream_bindings = args.upstream_bindings.resolve()
    if not (args.upstream_bindings / "vendor-prefixes.yaml").exists():
        sys.exit(
            f"validate: no bindings in {args.upstream_bindings}: run "
            "tools/modules.py update devicetree"
        )
    if not (args.bindings or args.all_trees or args.dtb):
        parser.error("nothing to check")

    ours = args.root / "dts" / "bindings"
    args.patches = args.patches.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp).resolve()
        if args.app:
            args.app = args.app.resolve()
            merged, args.patches = with_application(args, ours, tmp)
            args.bindings = [
                moved_binding(b, args, ours, merged) for b in args.bindings
            ]
            args.include += dtmap.provides.collect(args.root, args.app, "dt_include")[
                1:
            ]
            ours = merged
        prefixes = merged_vendor_prefixes(
            args.upstream_bindings, ours / "vendor-prefixes.txt", tmp
        )
        args.upstream = upstream_copy(args.upstream_bindings, args.patches, ours, tmp)
        schema = make_schema(args, ours, prefixes, tmp)
        failed = check_patched(args)
        if args.bindings:
            failed |= check_bindings(args, ours, args.bindings, schema, tmp)
        dtbs = [*args.dtb, *(compile_trees(args, tmp) if args.all_trees else [])]
        failed |= check_dtbs(args, dtbs, schema)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
