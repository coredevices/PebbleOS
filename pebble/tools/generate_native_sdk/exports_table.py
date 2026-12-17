# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The jump table of the app ABI, pebble/sdk/exports.tbl."""

import itertools

ABIS = ("common", "app", "worker", "undeclared", "deprecated", "superseded", "removed")


class Slot:
    def __init__(self, index, revision, abi, name, impl_name):
        self.index = index
        self.added_revision = revision
        self.abi = abi
        self.name = name
        self.impl_name = impl_name or name
        # The name of its shim in libpebble.a, see read_table().
        self.symbol = name
        # The revision of the slot that replaces it, if it is superseded.
        self.superseded_revision = None

    @property
    def removed(self):
        return self.abi == "removed"

    @property
    def deprecated(self):
        """Whether only binaries built against an older SDK call it."""
        return self.abi in ("deprecated", "superseded")

    @property
    def declared(self):
        """Whether the SDK headers declare it."""
        return self.abi in ("common", "app", "worker")

    @property
    def app_only(self):
        return self.abi == "app"

    @property
    def worker_only(self):
        return self.abi == "worker"


def read_table(path):
    """The slots of the table, in slot order."""
    slots = []
    with open(path) as f:
        for lineno, line in enumerate(f, 1):
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            fields = line.split()
            where = f"{path}:{lineno}"
            if len(fields) not in (4, 5):
                raise ValueError(f"{where}: expected <slot> <revision> <abi> <name> [<impl>]")
            index, revision, abi, name = fields[:4]
            if int(index) != len(slots):
                raise ValueError(f"{where}: slot {index} where {len(slots)} comes next")
            if abi not in ABIS:
                raise ValueError(f"{where}: abi {abi} is none of {', '.join(ABIS)}")
            if slots and int(revision) < slots[-1].added_revision:
                raise ValueError(f"{where}: revision {revision} is older than the slot before")
            impl = fields[4] if len(fields) == 5 else None
            if impl is not None and abi == "removed":
                raise ValueError(f"{where}: a removed slot points at no function")
            slots.append(Slot(int(index), int(revision), abi, name, impl))
    _supersede(path, slots)
    return slots


def _supersede(path, slots):
    """Check that the slots of a name supersede one another in turn, and give each one that
    supersedes another the symbol <name>__rev<revision>. The plain name stays the symbol of the
    first, so binaries built against an older SDK keep calling the slot they were built for."""
    by_name = {}
    for s in slots:
        by_name.setdefault(s.name, []).append(s)
    for name, chain in by_name.items():
        for old, new in itertools.pairwise(chain):
            if old.abi != "superseded":
                raise ValueError(f"{path}: more than one slot for {name}")
            if new.added_revision <= old.added_revision:
                raise ValueError(
                    f"{path}: {name} superseded by slot {new.index} of the same revision"
                )
            old.superseded_revision = new.added_revision
            new.symbol = f"{name}__rev{new.added_revision}"
        if chain[-1].abi == "superseded":
            raise ValueError(f"{path}: {name} superseded, but by no later slot")
