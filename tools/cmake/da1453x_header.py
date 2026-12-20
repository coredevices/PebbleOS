#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""DA1453X SPI flash boot header.

The boot ROM reads it at the start of the flash and copies the image that
follows, of the size it gives, into the RAM it then runs from.
"""

import argparse
import os
import struct

from intelhex import IntelHex

MAGIC = b"pP"
HEADER = struct.Struct(">2s4xH")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, help="binary image the header boots")
    parser.add_argument(
        "--address",
        required=True,
        type=lambda v: int(v, 0),
        help="address of the header in the Intel HEX file",
    )
    parser.add_argument("--output", required=True, help="Intel HEX file to write")
    args = parser.parse_args()

    size = os.path.getsize(args.image)
    if size > 0xFFFF:
        parser.error(f"{args.image}: {size} bytes, more than the header can give")

    ih = IntelHex()
    ih.frombytes(HEADER.pack(MAGIC, size), offset=args.address)
    ih.write_hex_file(args.output)


if __name__ == "__main__":
    main()
