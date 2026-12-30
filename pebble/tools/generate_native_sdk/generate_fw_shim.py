# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0

import json
import os.path

FUNCTION_PTR_FILE = "pebble.auto.c"
# The table's entries by index, for runtimes that dispatch app calls by name.
FUNCTION_LIST_FILE = "pebble.auto.json"


def function_list_entry(fn):
    """A table entry: its symbol, its implementation and, for a superseded entry, the revision
    that superseded it and the declaration of its implementation, which no header has under its
    name."""
    if fn.removed:
        return None
    entry = {"name": fn.symbol, "impl": fn.impl_name}
    if fn.superseded_revision is not None:
        entry["supersededRevision"] = fn.superseded_revision
        entry["declaration"] = fn.full_definition
    return entry


def gen_function_pointer_array(functions):
    output = []

    # Include headers for the standard functions
    output.append("#include <stdlib.h>")
    output.append("#include <stdio.h>")
    output.append("#include <string.h>")
    output.append("")

    for f in functions:
        if not f.removed and (not f.skip_definition or f.impl_name != f.name):
            output.append(f"extern void {f.impl_name}();")

    output.append("")
    output.append("const void* const g_pbl_system_tbl[] = {")

    function_ptrs = []
    for f in functions:
        if not f.removed:
            function_ptrs.append(f"&{f.impl_name}")
        else:
            function_ptrs.append("0")

    output.extend(f"  {f}," for f in function_ptrs)
    output.append("};")
    output.append("")

    return "\n".join(output)


def make_fw_shims(functions, pbl_output_dir):
    with open(os.path.join(pbl_output_dir, "pebble", FUNCTION_PTR_FILE), "w") as fptr_c:
        fptr_c.write(gen_function_pointer_array(functions))
    with open(os.path.join(pbl_output_dir, "pebble", FUNCTION_LIST_FILE), "w") as f:
        json.dump(
            [function_list_entry(fn) for fn in functions],
            f,
            indent=0,
        )
