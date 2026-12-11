# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))

from tools import modules


def git(*args, cwd):
    env = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_SYSTEM=os.devnull)
    return subprocess.check_output(
        ["git", "-c", "user.name=t", "-c", "user.email=t@example.com", *args],
        cwd=cwd,
        text=True,
        env=env,
    ).strip()


class TestModules(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = os.path.realpath(temp.name)

        self.upstream = os.path.join(self.temp, "upstream")
        os.makedirs(self.upstream)
        git("init", "-q", "-b", "main", cwd=self.upstream)
        self.first = self.commit("one")
        self.second = self.commit("two")

        self.deps = os.path.join(self.temp, "workspace", "deps")

        cache = os.path.join(self.temp, "cache")
        previous = os.environ.get(modules.CACHE_ENV)
        os.environ[modules.CACHE_ENV] = cache
        self.addCleanup(self.restore_cache, previous)

    @staticmethod
    def restore_cache(previous):
        if previous is None:
            os.environ.pop(modules.CACHE_ENV, None)
        else:
            os.environ[modules.CACHE_ENV] = previous

    def commit(self, content):
        with open(os.path.join(self.upstream, "file"), "w") as f:
            f.write(content)
        git("add", "file", cwd=self.upstream)
        git("commit", "-q", "-m", content, cwd=self.upstream)
        return git("rev-parse", "HEAD", cwd=self.upstream)

    def module(self, revision, extra=()):
        entries = [{"name": "lib", "url": self.upstream, "revision": revision}]
        return modules.parse(entries + list(extra), self.deps, "pbl.yml")["lib"]

    def content(self, module):
        with open(os.path.join(module.path, "file")) as f:
            return f.read()

    def test_modules_are_checked_out_by_name(self):
        module = self.module(self.second)
        self.assertEqual(module.path, os.path.join(self.deps, "lib"))

    def test_parse_rejects_a_bad_revision(self):
        with self.assertRaisesRegex(modules.ModuleError, "full commit hash"):
            self.module("not a ref")

    def test_parse_rejects_duplicates(self):
        extra = [{"name": "lib", "url": self.upstream, "revision": self.second}]
        with self.assertRaisesRegex(modules.ModuleError, "listed twice"):
            self.module(self.second, extra)

    def test_sync_checks_out_the_pinned_commit(self):
        module = self.module(self.second)
        self.assertEqual(modules.state(module), modules.MISSING)
        self.assertTrue(modules.sync(module))
        self.assertEqual(modules.state(module), modules.OK)
        self.assertEqual(self.content(module), "two")
        self.assertFalse(modules.sync(module))

    def test_sync_fetches_a_commit_no_ref_points_at(self):
        module = self.module(self.first)
        modules.sync(module)
        self.assertEqual(self.content(module), "one")

    def test_sync_follows_the_manifest(self):
        modules.sync(self.module(self.first))
        module = self.module(self.second)
        self.assertEqual(modules.state(module), modules.OUTDATED)
        self.assertTrue(modules.sync(module))
        self.assertEqual(self.content(module), "two")

    def test_checkouts_share_the_cache(self):
        modules.sync(self.module(self.second))
        other = modules.Module(
            "lib", os.path.join(self.temp, "other", "lib"), "/nonexistent", self.second
        )
        modules.sync(other)
        self.assertEqual(self.content(other), "two")

    def test_missing_state_ignores_the_repository_around(self):
        os.makedirs(self.deps)
        git("init", "-q", cwd=os.path.dirname(self.deps))
        module = self.module(self.second)
        os.makedirs(module.path)
        self.assertEqual(modules.state(module), modules.MISSING)

    def test_uncommitted_changes_stop_a_strict_sync(self):
        module = self.module(self.second)
        modules.sync(module)
        with open(os.path.join(module.path, "file"), "w") as f:
            f.write("mine")
        self.assertEqual(modules.state(module), modules.MODIFIED)
        with self.assertRaisesRegex(modules.ModuleError, "uncommitted changes"):
            modules.sync(module)
        self.assertEqual(self.content(module), "mine")

    def test_changes_are_built_from_when_allowed(self):
        module = self.module(self.first)
        modules.sync(module)
        with open(os.path.join(module.path, "file"), "w") as f:
            f.write("mine")
        module = self.module(self.second)
        self.assertEqual(modules.state(module), modules.LOCAL)
        with self.assertRaisesRegex(modules.ModuleError, "is not at"):
            modules.sync(module)
        self.assertFalse(modules.sync(module, modules.ALLOW))
        self.assertEqual(self.content(module), "mine")

        self.assertTrue(modules.sync(module, modules.FORCE))
        self.assertEqual(modules.state(module), modules.OK)
        self.assertEqual(self.content(module), "two")

    def test_a_branch_stops_a_strict_sync(self):
        module = self.module(self.first)
        modules.sync(module)
        git("checkout", "-q", "-b", "work", cwd=module.path)
        module = self.module(self.second)
        self.assertEqual(modules.state(module), modules.LOCAL)
        with self.assertRaisesRegex(modules.ModuleError, "on a branch"):
            modules.sync(module)
        self.assertFalse(modules.sync(module, modules.ALLOW))
        self.assertEqual(self.content(module), "one")

    def test_verify(self):
        module = self.module(self.second)
        with self.assertRaisesRegex(modules.ModuleError, "missing"):
            modules.verify([module])
        modules.sync(module)
        modules.verify([module])
        with open(os.path.join(module.path, "file"), "w") as f:
            f.write("mine")
        with self.assertRaisesRegex(modules.ModuleError, "modified"):
            modules.verify([module])
        modules.verify([module], allow=True)

    def test_offline(self):
        module = self.module(self.second)
        os.environ[modules.OFFLINE_ENV] = "1"
        self.addCleanup(os.environ.pop, modules.OFFLINE_ENV, None)
        with self.assertRaisesRegex(modules.ModuleError, "not in the cache"):
            modules.sync(module)
        del os.environ[modules.OFFLINE_ENV]
        modules.fetch(module)
        self.assertEqual(modules.state(module), modules.MISSING)
        os.environ[modules.OFFLINE_ENV] = "1"
        # No network from here: the repository is gone
        gone = modules.Module("lib", module.path, "/nonexistent", self.second)
        self.assertTrue(modules.sync(gone))
        self.assertEqual(self.content(gone), "two")

    def test_checkouts_are_copies_of_the_one_in_the_cache(self):
        module = self.module(self.second)
        modules.sync(module)
        pristine = os.path.join(
            os.environ[modules.CACHE_ENV], "checkouts", "lib", self.second
        )
        self.assertTrue(os.path.isfile(os.path.join(pristine, "file")))
        with open(os.path.join(module.path, "file"), "w") as f:
            f.write("mine")
        with open(os.path.join(pristine, "file")) as f:
            self.assertEqual(f.read(), "two")

    def test_a_cache_cleaned_behind_our_back_is_rebuilt(self):
        module = self.module(self.second)
        modules.sync(module)
        cache = os.environ[modules.CACHE_ENV]
        # As a temporary directory may be: files gone, directories left
        os.remove(os.path.join(cache, "lib.git", "HEAD"))
        modules.shutil.rmtree(
            os.path.join(cache, "checkouts", "lib", self.second, ".git")
        )
        modules.shutil.rmtree(module.path)
        self.assertTrue(modules.sync(module))
        self.assertEqual(self.content(module), "two")

    def test_kconfig_symbols(self):
        extra = [{"name": "tool", "url": "u", "revision": self.first, "kconfig": False}]
        entries = [{"name": "lib", "url": "u", "revision": self.first}, *extra]
        parsed = modules.parse(entries, self.deps, "pbl.yml")
        text = modules.kconfig_text(parsed.values())
        self.assertIn("config MODULE_LIB\n    bool\n", text)
        self.assertNotIn("MODULE_TOOL", text)

    def test_always_fetched(self):
        entries = [
            {"name": "lib", "url": "u", "revision": self.first, "fetch": "always"}
        ]
        self.assertTrue(modules.parse(entries, self.deps, "pbl.yml")["lib"].always)
        entries[0]["fetch"] = "sometimes"
        with self.assertRaisesRegex(modules.ModuleError, "on-demand"):
            modules.parse(entries, self.deps, "pbl.yml")

    def test_ref_revision(self):
        git("update-ref", "refs/pull/7/head", self.first, cwd=self.upstream)
        module = self.module("pull/7/head")
        self.assertFalse(module.pinned)
        self.assertTrue(modules.sync(module))
        self.assertEqual(modules.state(module), modules.OK)
        self.assertEqual(self.content(module), "one")

        # The ref moving is only seen when asked to look.
        git("update-ref", "refs/pull/7/head", self.second, cwd=self.upstream)
        self.assertFalse(modules.sync(module))
        self.assertTrue(modules.sync(module, refresh=True))
        self.assertEqual(self.content(module), "two")
        self.assertFalse(modules.sync(module, refresh=True))

    def test_ref_revision_replaces_a_pinned_one(self):
        modules.sync(self.module(self.second))
        module = self.module("main")
        self.assertEqual(modules.state(module), modules.OUTDATED)
        modules.sync(module)
        self.assertEqual(modules.state(module), modules.OK)
        self.assertEqual(modules.state(self.module(self.second)), modules.OK)

    def test_unknown_ref_fails(self):
        with self.assertRaisesRegex(modules.ModuleError, "has no ref"):
            modules.sync(self.module("pull/9/head"))

    def test_selected_by_the_configuration(self):
        module = self.module(self.second)
        dotconfig = os.path.join(self.temp, ".config")
        with open(dotconfig, "w") as f:
            f.write("CONFIG_MODULE_LIBRARY=y\n# CONFIG_MODULE_LIB is not set\n")
        self.assertEqual(modules.selected([module], dotconfig), [])
        with open(dotconfig, "w") as f:
            f.write("CONFIG_MODULE_LIB=y\n")
        self.assertEqual(modules.selected([module], dotconfig), [module])

    def test_unknown_commit_fails(self):
        with self.assertRaisesRegex(modules.ModuleError, "does not have"):
            modules.sync(self.module("f" * 40))


if __name__ == "__main__":
    unittest.main()
