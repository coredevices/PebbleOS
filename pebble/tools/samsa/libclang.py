# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0

"""Finds libclang when the clang package does not bring its own."""

import glob
import logging
import os
import re
import subprocess
import sys

import clang.cindex

logger = logging.getLogger(__name__)


def get_homebrew_llvm_lib_path():
    try:
        o = subprocess.check_output(["brew", "ls", "llvm"])
    except subprocess.CalledProcessError:
        # No brew llvm installed
        return None

    # Brittleness alert! Grepping output of `brew info llvm` for llvm bin path:
    m = re.search(".*/llvm-config", o.decode("utf8"))
    if m:
        llvm_config_path = m.group(0)

        o = subprocess.check_output([llvm_config_path, "--libdir"])
        llvm_lib_path = o.decode("utf8").strip()

        # Make sure --enable-clang and --enable-python options were used:
        if os.path.exists(os.path.join(llvm_lib_path, "libclang.dylib")) and glob.glob(
            os.path.join(llvm_lib_path, "python*", "site-packages", "clang")
        ):
            return llvm_lib_path
        else:
            logger.info(
                "Found llvm from homebrew, but not installed with"
                " --with-clang --with-python"
            )


def load_library():
    try:
        _ = clang.cindex.conf.lib
    except clang.cindex.LibclangError:
        pass
    else:
        return

    if sys.platform == "darwin":
        libclang_path = get_homebrew_llvm_lib_path()
        if not libclang_path:
            # Try using Xcode's libclang:
            logger.info("llvm from homebrew not found, trying Xcode's instead")
            xcode_path = (
                subprocess.check_output(["xcode-select", "--print-path"])
                .decode("utf8")
                .strip()
            )
            libclang_path = os.path.join(
                xcode_path, "Toolchains/XcodeDefault.xctoolchain/usr/lib"
            )
        clang.cindex.conf.set_library_path(libclang_path)
