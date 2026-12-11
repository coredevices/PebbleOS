# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import glob
import os
import sys

from pbl.command import PblCommand


class Test(PblCommand):
    group = "build"

    def __init__(self):
        super().__init__(
            "test",
            "Build and run the unit tests",
            "The unit tests are a CMake project of their own, built for the "
            "host. Anything this command does not recognize is passed straight "
            "to ctest, e.g. -R REGEX to select tests, or with --fuzz to "
            "libFuzzer.",
            accepts_unknown_args=True,
        )

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument(
            "-G",
            "--generator",
            default="Ninja",
            help="CMake generator (default: Ninja)",
        )
        parser.add_argument(
            "-C",
            "--coverage",
            action="store_true",
            help="Instrument the tests and write an lcov report",
        )
        parser.add_argument(
            "--no-images",
            action="store_true",
            help="Skip the image fixtures; only some tests need them",
        )
        parser.add_argument(
            "--build-only", action="store_true", help="Build the tests without running"
        )
        parser.add_argument(
            "--fuzz",
            action="append",
            metavar="TEST",
            help="Fuzz the syscalls of TEST, a test declared with FUZZ, or of "
            "all of them, under libFuzzer instead of running the tests; may be "
            "repeated. Files given replay inputs. Needs clang with its fuzzer "
            "runtime (see CC)",
        )
        parser.add_argument(
            "--fuzz-time",
            type=int,
            default=60,
            metavar="SECONDS",
            help="How long to fuzz each test (default: 60)",
        )
        parser.add_argument(
            "-r",
            "--root",
            action="append",
            metavar="ROOT",
            help="Only the tests of this test root, e.g. tests/unit (default: "
            "every root in pbl.yml); may be repeated",
        )
        return parser

    def do_run(self, args, unknown):
        build = self.test_dir()
        roots = [
            os.path.relpath(root, self.topdir)
            for root in self.workspace.test_roots("unit")
        ]
        if args.root:
            selected = [self._root(r) for r in args.root]
            unknown_roots = [r for r in selected if r not in roots]
            if unknown_roots:
                self.die(
                    f"not a unit test root: {', '.join(unknown_roots)} "
                    f"(roots: {', '.join(roots)})"
                )
            roots = selected

        if args.fuzz:
            return self._fuzz(args, unknown, roots)

        rc = self.run_cmd(
            [
                "cmake",
                "-B",
                str(build),
                "-S",
                os.path.join(self.topdir, "tests", "unit"),
                "-G",
                args.generator,
                "-DPBL_TEST_COVERAGE=" + ("ON" if args.coverage else "OFF"),
                "-DPBL_TEST_IMAGES=" + ("OFF" if args.no_images else "ON"),
                "-DPBL_TEST_ROOTS=" + ";".join(roots),
            ]
        )
        if rc:
            return rc
        rc = self.run_cmd(["cmake", "--build", str(build)])
        if rc or args.build_only:
            return rc

        # Always leave a JUnit report behind for CI to pick up, and use every
        # core unless the caller asked for a specific -j.
        cmd = [
            "ctest",
            "--test-dir",
            str(build),
            "--output-on-failure",
            "--output-junit",
            build.join("junit.xml"),
        ]
        if not any(a.startswith("-j") or a == "--parallel" for a in unknown):
            cmd += ["-j", str(os.cpu_count() or 1)]
        if args.coverage:
            # Counters left by a previous run would add up with this one's.
            for gcda in glob.glob(build.join("**", "*.gcda"), recursive=True):
                os.remove(gcda)
        rc = self.run_cmd(cmd + unknown)

        if args.coverage:
            rc = self._lcov_report(build, roots) or rc
        return rc

    def _fuzz(self, args, unknown, roots):
        """Build the fuzzers of tests with libFuzzer in a build directory of
        their own, then fuzz each in turn, their corpora kept from run to run,
        or replay the inputs given."""
        build = self._build_dir(self.workspace.test_dir + "-fuzz")
        rc = self.run_cmd(
            [
                "cmake",
                "-B",
                str(build),
                "-S",
                os.path.join(self.topdir, "tests", "unit"),
                "-G",
                args.generator,
                "-DPBL_TEST_FUZZ=ON",
                "-DPBL_TEST_IMAGES=OFF",
                "-DPBL_TEST_ROOTS=" + ";".join(roots),
            ]
        )
        if rc:
            return rc

        with open(build.join("fuzzers.txt")) as f:
            fuzzers = f.read().split()
        tests = fuzzers if args.fuzz == ["all"] else args.fuzz
        unknown_tests = [t for t in tests if t not in fuzzers]
        if unknown_tests:
            self.die(f"not declared with FUZZ: {', '.join(unknown_tests)}")
        replay = [os.path.abspath(a) for a in unknown if os.path.isfile(a)]
        if replay and len(tests) != 1:
            self.die("inputs replay on a single test")

        rc = self.run_cmd(
            ["cmake", "--build", str(build), "--target"] + [t + "_fuzz" for t in tests]
        )
        if rc or args.build_only:
            return rc

        env = dict(os.environ)
        env.setdefault("ASAN_OPTIONS", "detect_leaks=0")
        for test in tests:
            fuzzer = glob.glob(build.join("**", test, "fuzz"), recursive=True)[0]
            if replay:
                return self.run_cmd([fuzzer] + replay, env=env)

            corpus = build.join("corpus", test)
            artifacts = build.join("artifacts", test)
            os.makedirs(corpus, exist_ok=True)
            os.makedirs(artifacts, exist_ok=True)
            cmd = [
                fuzzer,
                f"-max_total_time={args.fuzz_time}",
                "-print_final_stats=1",
                "-artifact_prefix=" + artifacts + os.sep,
            ]
            # Every test is fuzzed, so that one failure does not hide others.
            rc = self.run_cmd(cmd + unknown + [corpus], env=env) or rc
        return rc

    def _root(self, root):
        """``root``, given from here or from the checkout, relative to the
        checkout."""
        path = os.path.abspath(root)
        if not os.path.isdir(path):
            path = os.path.join(self.topdir, root)
        return os.path.relpath(os.path.normpath(path), self.topdir)

    @staticmethod
    def _compiler_id(build):
        """The ID CMake gave the C compiler of ``build``, e.g. GNU or Clang."""
        for path in glob.glob(build.join("CMakeFiles", "*", "CMakeCCompiler.cmake")):
            with open(path) as f:
                for line in f:
                    if line.startswith("set(CMAKE_C_COMPILER_ID "):
                        return line.split('"')[1]
        return None

    def _lcov_report(self, build, roots):
        """Turn the gcov data the run produced into lcov.info, an HTML
        report and a Markdown summary."""
        info = build.join("lcov.info")
        html = build.join("lcov-html")
        # A source built for several platforms has functions on different
        # lines in each of its objects, and objects no test ran have no data.
        ignore = [
            "--ignore-errors",
            "inconsistent,inconsistent,unused,gcov,gcov,count,unsupported",
        ]
        # clang's gcov data is read with llvm-cov, which macOS's gcov is.
        gcov = []
        if self._compiler_id(build) == "Clang" and sys.platform.startswith("linux"):
            gcov = ["--gcov-tool", "llvm-cov", "--gcov-tool", "gcov"]
        # The report is about the code under test, not the tests, the
        # generated sources or third-party code.
        removed = [*roots, os.path.relpath(str(build), self.topdir), "third_party", "deps"]
        steps = [
            [
                "lcov",
                "--capture",
                "--parallel",
                "--directory",
                build,
                "-o",
                info,
                *gcov,
            ],
            ["lcov", "--extract", info, f"{self.topdir}/*", "-o", info],
            [
                "lcov",
                "--remove",
                info,
                *[f"{self.topdir}/{r}/*" for r in removed],
                "-o",
                info,
            ],
            ["genhtml", info, "--prefix", self.topdir, "--output-directory", html],
        ]
        for step in steps:
            rc = self.run_cmd(step + ["--quiet", *ignore])
            if rc:
                self.wrn("coverage report failed; are lcov 2 and genhtml installed?")
                return rc
        summary = build.join("coverage.md")
        with open(info) as f, open(summary, "w") as out:
            out.write(coverage_summary(f, self.topdir))
        self.inf(
            f"coverage report at {html}/index.html, summary at {summary}", color="green"
        )
        return 0


def _area(path):
    """The area a source belongs to: its directory under the top one."""
    parts = path.split("/")
    return "/".join(parts[:2]) if len(parts) > 2 else parts[0]


def _rate(hit, found):
    return f"{100 * hit / found:.1f}% ({hit}/{found})" if found else "-"


def coverage_summary(lines, topdir):
    """A Markdown summary of an lcov tracefile, overall and by area."""
    areas = {}
    path = None
    for line in lines:
        key, _, value = line.strip().partition(":")
        if key == "SF":
            path = _area(os.path.relpath(value, topdir))
            areas.setdefault(path, [0, 0, 0, 0])
        elif key in ("LH", "LF", "FNH", "FNF") and path:
            areas[path][("LH", "LF", "FNH", "FNF").index(key)] += int(value)

    total = [sum(a[i] for a in areas.values()) for i in range(4)]
    out = [
        "## Unit test coverage",
        "",
        "| | Lines | Functions |",
        "| --- | ---: | ---: |",
        f"| **Total** | {_rate(total[0], total[1])} | {_rate(total[2], total[3])} |",
        "",
        "Only sources built into a test count.",
        "",
        "<details><summary>By area</summary>",
        "",
        "| Area | Lines | Functions |",
        "| --- | ---: | ---: |",
    ]
    for area, (lh, lf, fnh, fnf) in sorted(areas.items()):
        out.append(f"| `{area}` | {_rate(lh, lf)} | {_rate(fnh, fnf)} |")
    out += ["", "</details>", ""]
    return "\n".join(out)
