# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import sys

PEBBLE_TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO_ROOT = os.path.dirname(os.path.dirname(PEBBLE_TOOLS))

for path in (os.path.join(REPO_ROOT, "tools"), PEBBLE_TOOLS):
    if path not in sys.path:
        sys.path.insert(0, path)
