#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Static analysis of a build's C sources with cppcheck and clang-tidy."""

import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

# Flags that change what the compiler predefines.
PREDEF_FLAG = re.compile(r"^-(m|std=|O|f)")
# GCC flags clang does not take, and those that only matter to a compilation.
CLANG_DROP = ("-fvar-tracking-assignments", "-specs=", "-W")
CLANG_DROP_WITH_ARG = ("-MT", "-MF", "-o")
FINDING = re.compile(
    r"^(?P<file>[^:]+):(?P<line>\d+):(?P<col>\d+): (?P<severity>\w+): (?P<msg>.*) \[(?P<id>[^]]+)\]$"
)
MISRA_ID = re.compile(r"^misra-c2012-(?P<rule>[\d.]+)$")


class Build:
    """The C sources of a build in scope, and how its compiler sees them."""

    def __init__(self, args):
        self.base = os.path.realpath(args.base)
        self.build_dir = os.path.realpath(args.build_dir)
        self.compiler = args.compiler
        self.scopes = args.scope
        self.excludes = [os.path.relpath(self.build_dir, self.base), *args.exclude]

        out = subprocess.check_output(
            [args.ninja, "-C", self.build_dir, "-t", "compdb"], text=True
        )
        self.entries = []
        for entry in json.loads(out):
            path = os.path.join(entry["directory"], entry["file"])
            if not path.endswith(".c") or not self.in_scope(path):
                continue
            cargs = self.compiler_args(entry)
            if cargs is not None:
                self.entries.append((entry, cargs))
        if not self.entries:
            sys.exit("no sources to analyze")

        self.flags = [a for a in self.entries[0][1] if PREDEF_FLAG.match(a)]
        std = next(
            (f[len("-std=") :] for f in self.flags if f.startswith("-std=")), "c23"
        )
        self.std = std.replace("gnu", "c")
        self.includes = self.system_includes()
        out = subprocess.check_output([self.compiler, "--version"], text=True)
        self.is_clang = "clang" in out

    def compiler_args(self, entry):
        args = (
            entry["arguments"]
            if "arguments" in entry
            else shlex.split(entry["command"])
        )
        # Drop launchers such as ccache.
        for i, arg in enumerate(args):
            if os.path.realpath(arg) == os.path.realpath(self.compiler):
                return args[i + 1 :]
        return None

    def in_scope(self, path):
        rel = os.path.relpath(os.path.realpath(path), self.base)
        if rel.startswith(".."):
            return False
        if any(rel == e or rel.startswith(e + os.sep) for e in self.excludes):
            return False
        return any(
            s == "." or rel == s or rel.startswith(s + os.sep) for s in self.scopes
        )

    def system_includes(self):
        proc = subprocess.run(
            [self.compiler, *self.flags, "-E", "-v", "-x", "c", os.devnull],
            capture_output=True,
            text=True,
            check=True,
        )
        includes = []
        searching = False
        for line in proc.stderr.splitlines():
            if line.startswith("#include <...>"):
                searching = True
            elif line.startswith("End of search list"):
                break
            elif searching:
                path = line.strip().removesuffix(" (framework directory)")
                includes.append(os.path.realpath(path))
        return includes

    def predefined_macros(self):
        macros = subprocess.check_output(
            [self.compiler, *self.flags, "-dM", "-E", "-x", "c", os.devnull], text=True
        )
        # cppcheck defines the version of the --std it is given.
        return [
            line for line in macros.splitlines(True) if "__STDC_VERSION__" not in line
        ]

    def clang_target(self):
        machine = subprocess.check_output(
            [self.compiler, "-dumpmachine"], text=True
        ).strip()
        arch = machine.split("-")[0]
        if arch.startswith("riscv"):
            bits = (
                "32" if any(f.startswith("-mabi=ilp32") for f in self.flags) else "64"
            )
            return f"riscv{bits}-unknown-elf"
        return f"{arch}-none-eabi"

    def gcc_include_dirs(self):
        """The directories of GCC's own headers, which clang brings its own of."""
        out = subprocess.check_output(
            [self.compiler, "-print-file-name=include"], text=True
        )
        include = os.path.realpath(out.strip())
        return {include, include + "-fixed"}


def report(build, path):
    """The findings in scope, from a report in the compiler's format."""
    findings = set()
    with open(path) as f:
        for line in f:
            m = FINDING.match(line.rstrip("\n"))
            if not m:
                continue
            src = os.path.realpath(m["file"])
            # Headers out of scope, such as the C library's, are not ours to fix.
            if not build.in_scope(src):
                continue
            check, msg = m["id"], m["msg"]
            rule = MISRA_ID.match(check)
            if rule:
                msg = f"MISRA C:2012 rule {rule['rule']}"
            rel = os.path.relpath(src, build.base)
            # A header is reported once per source including it.
            findings.add(
                (rel, int(m["line"]), int(m["col"]), m["severity"], msg, check)
            )
    return findings


def run_cppcheck(build, args, out_dir):
    cppcheck = shutil.which("cppcheck")
    if not cppcheck:
        sys.exit("cppcheck not found, install it first")
    os.makedirs(out_dir, exist_ok=True)

    predef = os.path.join(out_dir, "predef.h")
    with open(predef, "w") as f:
        f.writelines(build.predefined_macros())
    project = os.path.join(out_dir, "compile_commands.json")
    with open(project, "w") as f:
        json.dump([e for e, _ in build.entries], f, indent=1)

    cache = os.path.join(out_dir, "cache")
    path = os.path.join(out_dir, "report.txt")
    cmd = [
        cppcheck,
        f"--project={project}",
        f"--std={build.std}",
        f"--include={predef}",
        *[f"-I{i}" for i in build.includes],
        "--library=gnu",
        "--enable=warning,style,performance,portability",
        "--inline-suppr",
        "--quiet",
        f"-j{args.jobs}",
        f"--cppcheck-build-dir={cache}",
        "--template={file}:{line}:{column}: {severity}: {message} [{id}]",
        f"--output-file={path}",
    ]
    if args.misra:
        # The addon does not know C23's nullptr.
        cmd += ["--addon=misra", "-Dnullptr=((void*)0)"]
    cmd += [f"--suppressions-list={s}" for s in args.suppressions]

    # The cache only tracks the sources: start over when anything else changes.
    key = hashlib.sha256("\0".join(cmd).encode())
    for p in [project, *args.suppressions]:
        with open(p, "rb") as f:
            key.update(f.read())
    stamp = os.path.join(cache, "stamp")
    old_key = None
    if os.path.exists(stamp):
        with open(stamp) as f:
            old_key = f.read()
    if old_key != key.hexdigest():
        shutil.rmtree(cache, ignore_errors=True)
        os.makedirs(cache)
        with open(stamp, "w") as f:
            f.write(key.hexdigest())

    subprocess.run(cmd, check=True)
    return report(build, path)


def clang_args(build, cargs, src):
    """Compiler arguments of a source, for clang to parse it like the compiler of the build."""
    args = []
    skip = False
    for arg in cargs:
        if skip:
            skip = False
        elif arg in CLANG_DROP_WITH_ARG:
            skip = True
        elif arg in ("-c", "-MD") or arg.startswith(CLANG_DROP):
            pass
        elif os.path.realpath(arg) != os.path.realpath(src):
            args.append(arg)
    if build.is_clang:
        return [build.compiler, *args, "-w", "-c", src]
    gcc_dirs = build.gcc_include_dirs()
    includes = [f"-isystem{i}" for i in build.includes if i not in gcc_dirs]
    return [
        "clang",
        f"--target={build.clang_target()}",
        *args,
        *includes,
        "-w",
        "-c",
        src,
    ]


def run_clang_tidy(build, args, out_dir):
    clang_tidy = shutil.which("clang-tidy")
    if not clang_tidy:
        sys.exit(
            "clang-tidy not found, install it first (pip install -r requirements.txt)"
        )
    os.makedirs(out_dir, exist_ok=True)

    db = []
    for entry, cargs in build.entries:
        src = os.path.join(entry["directory"], entry["file"])
        db.append(
            {
                "directory": entry["directory"],
                "file": src,
                "arguments": clang_args(build, cargs, src),
            }
        )
    with open(os.path.join(out_dir, "compile_commands.json"), "w") as f:
        json.dump(db, f, indent=1)

    def tidy(entry):
        cmd = [
            clang_tidy,
            "-p",
            out_dir,
            f"--config-file={args.clang_tidy}",
            "--quiet",
            "--header-filter=.*",
            entry["file"],
        ]
        # Findings make it exit with 1; they are read from its output.
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
        return proc.stdout

    path = os.path.join(out_dir, "report.txt")
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool, open(path, "w") as f:
        f.writelines(pool.map(tidy, db))
    return report(build, path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ninja", required=True)
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--base", required=True, help="source tree root")
    parser.add_argument("--compiler", required=True, help="C compiler of the build")
    parser.add_argument(
        "--scope",
        action="append",
        required=True,
        help="path to analyze, relative to --base",
    )
    parser.add_argument("--exclude", action="append", default=[], help="path to skip")
    parser.add_argument("--output-dir", required=True)
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    parser.add_argument("--cppcheck", action="store_true", help="run cppcheck")
    parser.add_argument(
        "--misra", action="store_true", help="check MISRA C:2012 with cppcheck"
    )
    parser.add_argument(
        "--suppressions", action="append", default=[], help="cppcheck suppressions file"
    )
    parser.add_argument(
        "--clang-tidy", metavar="CONFIG", help="run clang-tidy with CONFIG"
    )
    args = parser.parse_args()

    build = Build(args)
    findings = set()
    if args.cppcheck:
        findings |= run_cppcheck(build, args, os.path.join(args.output_dir, "cppcheck"))
    if args.clang_tidy:
        findings |= run_clang_tidy(
            build, args, os.path.join(args.output_dir, "clang-tidy")
        )

    for rel, line, col, severity, msg, check in sorted(findings):
        print(f"{rel}:{line}:{col}: {severity}: {msg} [{check}]")
    print(f"{len(findings)} finding(s) in {len(build.entries)} source(s)")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
