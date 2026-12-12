# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Groups of sources tests pull in with pbl_unit_test(... MODULES ...).

pbl_test_module(pfs
  SOURCES
    subsys/fs/pfs/pfs.c
    subsys/fs/fs.c
    subsys/fs/pfs/pfs_fs.c
    tests/unit/support/fakes/fake_pfs.c
    subsys/fs/pfs/flash_translation.c
    tests/unit/support/fakes/fake_spi_flash.c
)

pbl_test_module(settings
  REQUIRES pfs
  SOURCES
    subsys/settings/settings.c
    subsys/settings/raw_iter.c
)

pbl_test_module(kraepelin
  SOURCES
    lib/kraepelin/kraepelin.c
)

pbl_test_module(vanhees
  SOURCES
    lib/vanhees/vanhees.c
)
