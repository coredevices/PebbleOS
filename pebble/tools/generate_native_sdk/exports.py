# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0

import itertools
import json
import logging

logger = logging.getLogger(__name__)

INTERNAL_REVISION = 999


class Export:
    def __init__(self, v, app_only, worker_only, deprecated):
        self.name = v["name"]
        self.type = v["type"]

        self.comment = None
        self.app_only = v.get("appOnly", app_only)
        self.worker_only = v.get("workerOnly", worker_only)
        self.include_after = v.get("includeAfter", [])
        self.deprecated = deprecated or v.get("deprecated", False)

    def complete(self):
        return True


class FullExport(Export):
    def __init__(self, v, app_only, worker_only, deprecated):
        super().__init__(v, app_only, worker_only, deprecated)

        self.full_definition = None
        self.impl_name = v.get("implName", self.name)
        # A define whose value depends on the platform, see docs/sdk/exporting.md.
        self.selected_by = v.get("selectedBy")
        self.sdk_definition = v.get("sdkDefinition")
        self.runtime_feature = v.get("runtimeFeature")
        self.rejected_by = v.get("rejectedBy")
        self.runtime_call = v.get("runtimeCall")

    def complete(self):
        return self.full_definition is not None


class FunctionExport(FullExport):
    def __init__(self, v, app_only, worker_only, deprecated):
        super().__init__(v, app_only, worker_only, deprecated)

        self.removed = False
        self.skip_definition = v.get("skipDefinition", False)
        self.added_revision = int(v["addedRevision"])
        self.sort_name = v.get("sortName", self.name)
        # The name of its jump table slot, and of its shim in libpebble.a, see symbol_name().
        self.symbol = self.name
        # The revision a newer entry of the same name took over at, if this platform reached it.
        self.superseded_revision = None

        if v.get("removed", False):
            self.removed = True
        else:
            self.impl_name = v.get("implName", self.name)

    def complete(self):
        if self.removed or self.skip_definition:
            return True

        return super().complete()


class Group:
    def __init__(
        self,
        export,
        parent_group,
        app_only,
        worker_only,
        current_revision,
        deprecated,
    ):
        self.name = export["name"]
        self.parent_group = parent_group
        self.app_only = export.get("appOnly", app_only)
        self.worker_only = export.get("workerOnly", worker_only)
        self.deprecated = export.get("deprecated", False) or deprecated
        self.exports = parse_exports_list(
            export["exports"],
            current_revision,
            self,
            self.app_only,
            self.worker_only,
            self.deprecated,
        )
        self.comment = None
        self.display_name = None

    def group_stack(self):
        stack = [
            self.name,
        ]
        parent_iter = self.parent_group
        while parent_iter is not None:
            stack.insert(0, parent_iter.name)
            parent_iter = parent_iter.parent_group
        return stack

    def qualified_name(self):
        return self.group_stack.join("_")


def symbol_name(e):
    """The shim symbol of an export definition.

    A function that supersedes another one takes a name of its own, which its declaration binds
    the plain name to. The plain name stays the symbol of the oldest entry, so objects built
    against an older SDK keep calling the slot they were built for.
    """
    if e.get("supersedes"):
        return f"{e['name']}__rev{e['addedRevision']}"
    return e["name"]


def _revision(e):
    return int(e.get("addedRevision", INTERNAL_REVISION))


def check_superseding(export_definition_list):
    """Check that functions sharing a name supersede one another in turn, and mark each one that
    supersedes another with "supersedes"."""
    by_name = {}

    def collect(entries):
        for e in entries:
            if e["type"] == "group":
                collect(e["exports"])
            elif e["type"] == "function":
                by_name.setdefault(e["name"], []).append(e)
            elif "supersededRevision" in e:
                raise RuntimeError(
                    f"{e['type']} {e['name']}: only a function can be superseded"
                )

    collect(export_definition_list)

    for name, entries in by_name.items():
        for e in entries:
            if "supersededRevision" not in e:
                continue
            if e.get("internal", False) or e.get("deprecated", False):
                raise RuntimeError(
                    f"{name}: an internal or deprecated function cannot be superseded"
                )
            if int(e["supersededRevision"]) <= _revision(e):
                raise RuntimeError(
                    f"{name}: superseded at revision {e['supersededRevision']}, "
                    f"not after it was added"
                )
        chain = sorted(entries, key=_revision)
        for old, new in itertools.pairwise(chain):
            if "supersededRevision" not in old or int(
                old["supersededRevision"]
            ) != _revision(new):
                raise RuntimeError(
                    f"{name}: exported again at revision {_revision(new)}, which does not "
                    f"supersede the entry of revision {_revision(old)}"
                )
            new["supersedes"] = True
        if "supersededRevision" in chain[-1]:
            raise RuntimeError(
                f"{name}: superseded at revision {chain[-1]['supersededRevision']}, but no "
                f"function of that name is added then"
            )


def parse_exports_list(
    export_definition_list,
    current_revision,
    parent_group=None,
    app_only=False,
    worker_only=False,
    deprecated=False,
):
    exports = []

    for e in export_definition_list:
        # Functions marked internal must be assigned a revision number to be sorted later
        if e.get("internal", False):
            if "addedRevision" in e:
                raise RuntimeError(
                    "Internal symbol {} should not have an addedRevision property".format(
                        e["name"]
                    )
                )
            else:
                e["addedRevision"] = INTERNAL_REVISION
        if "addedRevision" in e:
            added_revision = int(e["addedRevision"])
            if added_revision > current_revision:
                if added_revision != INTERNAL_REVISION:
                    logger.warning(
                        "Omitting '%s' from SDK export because its revision (%d) "
                        "is higher than the current revision (%d)",
                        e["name"],
                        added_revision,
                        current_revision,
                    )
                continue

        # An entry superseded at a revision the SDK has reached keeps its jump table slot and
        # symbol for existing apps and objects but leaves the headers, like a deprecated one.
        superseded_revision = e.get("supersededRevision")
        superseded = (
            superseded_revision is not None
            and int(superseded_revision) <= current_revision
        )

        if e["type"] == "group":
            exports.append(
                Group(
                    e,
                    parent_group,
                    app_only,
                    worker_only,
                    current_revision,
                    deprecated,
                )
            )
        elif e["type"] == "forward_struct":
            exports.append(Export(e, app_only, worker_only, deprecated))
        elif e["type"] == "function":
            f = FunctionExport(e, app_only, worker_only, deprecated or superseded)
            f.symbol = symbol_name(e)
            if superseded:
                f.superseded_revision = int(superseded_revision)
            exports.append(f)
        elif e["type"] == "type" or e["type"] == "define":
            exports.append(FullExport(e, app_only, worker_only, deprecated))
        else:
            raise RuntimeError(
                'Unknown type "{}" in export "{}"'.format(e["type"], e["name"])
            )

    return exports


def parse_export_file(filename, internal_sdk_build):
    with open(filename, "r") as f:
        shim_defs = json.load(f)
        file_revision = int(shim_defs["revision"])

        if file_revision >= INTERNAL_REVISION - 12:
            raise RuntimeError(
                f"File revision at {file_revision:d} is approaching INTERNAL_REVISION at {INTERNAL_REVISION:d}"
            )

        current_revision = INTERNAL_REVISION if internal_sdk_build else file_revision
        check_superseding(shim_defs["exports"])
        exports = parse_exports_list(
            shim_defs["exports"],
            current_revision,
        )

    return shim_defs["files"], exports


def walk_tree(exports_tree, func, include_groups=False):
    """Call func on every Export in our tree"""
    for e in exports_tree:
        if isinstance(e, Group):
            if include_groups:
                func(e)
            walk_tree(e.exports, func, include_groups)
        else:
            func(e)
