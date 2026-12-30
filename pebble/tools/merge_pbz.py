#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2025 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import argparse
import zipfile


def merge_pbz_files(slot0_pbz, slot1_pbz, output_pbz):
    """Merge two .pbz files into a single .pbz file with slot0 and slot1 folders."""

    with zipfile.ZipFile(output_pbz, "w", zipfile.ZIP_DEFLATED) as zip_out:
        for slot, pbz in (("slot0", slot0_pbz), ("slot1", slot1_pbz)):
            with zipfile.ZipFile(pbz) as zip_in:
                for info in zip_in.infolist():
                    if not info.is_dir():
                        zip_out.writestr(f"{slot}/{info.filename}", zip_in.read(info))


def main():
    parser = argparse.ArgumentParser(
        description="Merge two .pbz files into one with slot0 and slot1 folders"
    )
    parser.add_argument("--slot0-pbz", required=True, help="Path to slot0 .pbz file")
    parser.add_argument("--slot1-pbz", required=True, help="Path to slot1 .pbz file")
    parser.add_argument("--output", required=True, help="Path to output .pbz file")

    args = parser.parse_args()

    merge_pbz_files(args.slot0_pbz, args.slot1_pbz, args.output)
    print(
        f"Successfully merged {args.slot0_pbz} and {args.slot1_pbz} into {args.output}"
    )


if __name__ == "__main__":
    main()
