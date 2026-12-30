#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Query MAINTAINERS.yml, check it, and assign pull requests from it."""

import argparse
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
STATUSES = ("maintained", "odd-fixes", "orphaned")
KEYS = {"status", "maintainers", "collaborators", "files", "files-exclude"}
LOGIN_RE = re.compile(r"^[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})$")
MAX_REVIEWERS = 15


def glob_to_regex(pattern):
    """`*` and `?` stay within a path component, `**` crosses them, a
    trailing `/` matches the directory and everything below."""
    prefix = pattern.endswith("/")
    out = []
    i = 0
    while i < len(pattern):
        c = pattern[i]
        if pattern.startswith("**/", i):
            out.append("(?:.*/)?")
            i += 3
        elif pattern.startswith("**", i):
            out.append(".*")
            i += 2
        elif c == "*":
            out.append("[^/]*")
            i += 1
        elif c == "?":
            out.append("[^/]")
            i += 1
        else:
            out.append(re.escape(c))
            i += 1
    if prefix:
        out[-1] = "(?:/.*)?"
    return re.compile("".join(out) + r"\Z")


class Area:
    def __init__(self, name, data):
        self.name = name
        self.status = data.get("status")
        self.maintainers = data.get("maintainers") or []
        self.collaborators = data.get("collaborators") or []
        self.files = data.get("files") or []
        self.files_exclude = data.get("files-exclude") or []
        self._inc = [glob_to_regex(p) for p in self.files]
        self._exc = [glob_to_regex(p) for p in self.files_exclude]
        self.extra_keys = set(data) - KEYS

    def specificity(self, path):
        """Literal length of the longest matching pattern, 0 if none."""
        if any(r.match(path) for r in self._exc):
            return 0
        return max(
            (
                len(re.sub(r"[*?]", "", p)) + 1
                for p, r in zip(self.files, self._inc)
                if r.match(path)
            ),
            default=0,
        )

    def matches(self, path):
        return self.specificity(path) > 0


def load(path):
    with open(path) as f:
        data = yaml.safe_load(f)
    if not isinstance(data, dict):
        sys.exit(f"{path}: expected a mapping of areas")
    return [Area(name, d or {}) for name, d in data.items()]


def areas_for(areas, path):
    return [a for a in areas if a.matches(path)]


def rank(areas, paths):
    """Areas touched by paths. Each path counts for its most specific areas
    only; areas owning the most paths come first, then the most specific."""
    stats = {}
    for path in paths:
        specs = {a.name: a.specificity(path) for a in areas}
        best = max(specs.values(), default=0)
        for name, spec in specs.items():
            if spec:
                owned, total = stats.get(name, (0, 0))
                stats[name] = (owned + (spec == best), total + spec)
    order = sorted(stats, key=lambda n: stats[n], reverse=True)
    by_name = {a.name: a for a in areas}
    return [(by_name[n], stats[n][0]) for n in order]


def tracked_files():
    out = subprocess.run(
        ["git", "ls-files"], cwd=ROOT, check=True, capture_output=True, text=True
    )
    return out.stdout.splitlines()


def cmd_check(args):
    areas = load(args.file)
    files = tracked_files()
    errors = []

    names = [a.name for a in areas]
    if names != sorted(names, key=str.lower):
        errors.append(f"{args.file}: areas are not sorted alphabetically")

    for a in areas:
        where = f"{args.file}: {a.name}"
        for key, items in (("files", a.files), ("files-exclude", a.files_exclude)):
            if items != sorted(items):
                errors.append(f"{where}: {key} are not sorted")
        if a.extra_keys:
            errors.append(f"{where}: unknown keys {sorted(a.extra_keys)}")
        if a.status not in STATUSES:
            errors.append(f"{where}: status must be one of {', '.join(STATUSES)}")
        if a.status == "maintained" and not a.maintainers:
            errors.append(f"{where}: a maintained area needs maintainers")
        if not a.files:
            errors.append(f"{where}: no files")
        for login in a.maintainers + a.collaborators:
            if not isinstance(login, str) or not LOGIN_RE.match(login):
                errors.append(f"{where}: invalid GitHub login {login!r}")
        dup = set(a.maintainers) & set(a.collaborators)
        if dup:
            errors.append(f"{where}: both maintainer and collaborator: {sorted(dup)}")
        for pattern, regex in zip(a.files + a.files_exclude, a._inc + a._exc):
            if not any(regex.match(f) for f in files):
                errors.append(f"{where}: {pattern!r} matches no file")

    orphans = [f for f in files if not areas_for(areas, f)]
    for f in orphans:
        errors.append(f"{f}: not covered by any area")

    for e in errors:
        print(e, file=sys.stderr)
    return 1 if errors else 0


def cmd_path(args):
    areas = load(args.file)
    for a, _ in rank(areas, [p.rstrip("/") for p in args.paths]):
        print(f"{a.name} ({a.status})")
        print(f"  maintainers:   {', '.join(a.maintainers) or '-'}")
        if a.collaborators:
            print(f"  collaborators: {', '.join(a.collaborators)}")
    return 0


class GitHub:
    def __init__(self, repo, token):
        self.repo = repo
        self.token = token

    def request(self, method, path, body=None):
        url = path if path.startswith("https://") else f"https://api.github.com{path}"
        req = urllib.request.Request(
            url,
            method=method,
            data=json.dumps(body).encode() if body is not None else None,
            headers={
                "Accept": "application/vnd.github+json",
                "Authorization": f"Bearer {self.token}",
                "X-GitHub-Api-Version": "2022-11-28",
            },
        )
        with urllib.request.urlopen(req) as resp:
            data = resp.read()
            link = resp.headers.get("Link", "")
        nxt = re.search(r'<([^>]+)>;\s*rel="next"', link)
        return (json.loads(data) if data else None), (nxt.group(1) if nxt else None)

    def get_all(self, path):
        items = []
        url = f"{path}{'&' if '?' in path else '?'}per_page=100"
        while url:
            page, url = self.request("GET", url)
            items.extend(page)
        return items

    def try_post(self, path, body):
        try:
            self.request("POST", path, body)
            return True
        except urllib.error.HTTPError as e:
            print(f"::warning::POST {path} {body}: {e.code} {e.read().decode()}")
            return False


def cmd_assign(args):
    areas = load(args.file)
    gh = GitHub(args.repo, os.environ["GITHUB_TOKEN"])
    base = f"/repos/{args.repo}"

    pr, _ = gh.request("GET", f"{base}/pulls/{args.pr}")
    if pr["draft"]:
        print("Draft pull request, skipping")
        return 0
    author = pr["user"]["login"]
    files = [f["filename"] for f in gh.get_all(f"{base}/pulls/{args.pr}/files")]

    ranked = []
    for a, count in rank(areas, files):
        print(f"{a.name}: {count} files")
        ranked.append(a)

    if not pr["assignees"]:
        assignee = next(
            (m for a in ranked for m in a.maintainers if m.lower() != author.lower()),
            None,
        )
        if assignee:
            print(f"Assigning {assignee}")
            if not args.dry_run:
                gh.try_post(
                    f"{base}/issues/{args.pr}/assignees", {"assignees": [assignee]}
                )

    seen = {author.lower()}
    seen |= {u["login"].lower() for u in pr["requested_reviewers"]}
    seen |= {
        r["user"]["login"].lower()
        for r in gh.get_all(f"{base}/pulls/{args.pr}/reviews")
        if r["user"]
    }
    budget = MAX_REVIEWERS - len(pr["requested_reviewers"])
    reviewers = []
    for a in ranked:
        for login in a.maintainers + a.collaborators:
            if login.lower() not in seen and len(reviewers) < budget:
                seen.add(login.lower())
                reviewers.append(login)

    for login in reviewers:
        print(f"Requesting review from {login}")
        if not args.dry_run:
            gh.try_post(
                f"{base}/pulls/{args.pr}/requested_reviewers", {"reviewers": [login]}
            )
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-f", "--file", default=ROOT / "MAINTAINERS.yml", type=Path)
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("check", help="validate the file and its coverage")

    p = sub.add_parser("path", help="show the areas and people for paths")
    p.add_argument("paths", nargs="+")

    p = sub.add_parser("assign", help="assign a pull request and request reviews")
    p.add_argument("--repo", required=True)
    p.add_argument("--pr", required=True, type=int)
    p.add_argument("--dry-run", action="store_true")

    args = parser.parse_args()
    return {"check": cmd_check, "path": cmd_path, "assign": cmd_assign}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
