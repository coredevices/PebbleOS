#!/usr/bin/env python
# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0


import argparse
import os
import struct
import sys
from array import array
from io import StringIO

import generate_c_byte_array
import png
from pebble_image_routines import (
    get_reduction_func,
    num_colors_to_bitdepth,
    rgba32_triplet_to_argb8,
)

SCALE_TO_GCOLOR8 = 64

# An array type whose items are 4 bytes, one RGBA8 pixel each.
_PIXEL_TYPECODE = next(t for t in "IL" if array(t).itemsize == 4)

WHITE_COLOR_MAP = {
    "white": 1,
    "black": 0,
    "transparent": 0,
}

BLACK_COLOR_MAP = {
    "white": 0,
    "black": 1,
    "transparent": 0,
}

# translates bitdepth to supported PBI format
# 0 is special case of legacy 1Bit format
bitdepth_dict = {
    0: 0,  # GBitmapFormat1Bit
    8: 1,  # GBitmapFormat8Bit
    1: 2,  # GBitmapFormat1BitPalette
    2: 3,  # GBitmapFormat2BitPalette
    4: 4,
}  # GBitmapFormat4BitPalette

FORMAT_BW = "bw"
FORMAT_COLOR = "color"
FORMAT_COLOR_RAW = "color_raw"  # forces output to be ARGB8 (no palette)

FORMAT_CHOICES = [FORMAT_BW, FORMAT_COLOR, FORMAT_COLOR_RAW]
DEFAULT_FORMAT = FORMAT_BW

TRUNCATE = "truncate"
NEAREST = "nearest"
COLOR_REDUCTION_CHOICES = [TRUNCATE, NEAREST]
DEFAULT_COLOR_REDUCTION = NEAREST

# Bitmap struct only contains a color palette for GBitmapFormat(1/2/4)BitPalette

# Bitmap struct (NB: All fields are little-endian)
# See docs/reference/formats/pbi.md for the rendered spec.
#             (uint16_t) row_size_bytes
#             (uint16_t) info_flags
#                    bit      0 : is heap allocated (must be zero for bitmap files)
#                    bits  1-3  : bitmap_format
#                    bit      4 : is palette heap allocated (must be zero for bitmap files)
#                    bits  5-11 : reserved, must be 0
#                    bits 12-15 : file version
#             (int16_t)  bounds.origin.x (legacy, ignored by the firmware)
#             (int16_t)  bounds.origin.y (legacy, ignored by the firmware)
#             (int16_t)  bounds.size.w
#             (int16_t)  bounds.size.h
#             (uint8_t)[] image data (row_size_bytes-aligned, 0-padded rows of bits)
# [optional]  (uint8_t)[] argb8 palette data (0-padded to 2 ** bitdepth)


class PebbleBitmap:
    def __init__(
        self,
        path,
        color_map=WHITE_COLOR_MAP,
        bitmap_format=DEFAULT_FORMAT,
        color_reduction_method=DEFAULT_COLOR_REDUCTION,
        crop=True,
        bitdepth=None,
        palette_name="pebble64",
    ):
        self.palette_name = palette_name
        self.version = 1
        self.path = path
        self.name, _ = os.path.splitext(os.path.basename(path))
        self.color_map = color_map
        self.palette = None  # only used in color mode for <=16 colors
        self.bitdepth = bitdepth  # number of bits per pixel, 0 for legacy b&w
        if bitmap_format == FORMAT_BW:
            self.bitdepth = 0
        self.bitmap_format = bitmap_format
        self.color_reduction_method = color_reduction_method
        width, height, pixels, _metadata = png.Reader(filename=path).asRGBA8()

        # Rows of pixels, each an RGBA8 pixel packed in one integer. Images
        # hold few distinct colors, so each is converted once and looked up.
        self._im_rows = []
        for row in pixels:
            words = array(_PIXEL_TYPECODE)
            words.frombytes(bytes(row))
            self._im_rows.append(words)

        self._im_size = (width, height)
        self._set_bbox(crop)

    @staticmethod
    def _rgba(word):
        return tuple(struct.pack("=I", word))

    def _convert_row(self, row, convert, cache, start, end):
        """The pixels of ``row`` from ``start`` to ``end``, each converted
        once per distinct color by ``convert``."""
        words = row[start:end]
        for word in set(words).difference(cache):
            cache[word] = convert(*self._rgba(word))
        return [cache[word] for word in words]

    def _argb8(self, r, g, b, a):
        """A pixel as the ARGB8 color it reduces to in the palette."""
        fn = get_reduction_func(self.palette_name, self.color_reduction_method)
        r, g, b, a = fn(r, g, b, a)
        if a == 0:
            # clear values in transparent pixels
            r, g, b = (0, 0, 0)
        return rgba32_triplet_to_argb8(r, g, b, a)

    def _argb8_rows(self):
        """The ARGB8 colors of the bitmap, row by row."""
        cache = {}
        return [
            self._convert_row(
                self._im_rows[row], self._argb8, cache, self.x, self.x + self.w
            )
            for row in range(self.y, self.y + self.h)
        ]

    def _set_bbox(self, crop=True):
        left, top = (0, 0)
        right, bottom = self._im_size

        if crop:
            alphas = [[self._rgba(word)[3] for word in row] for row in self._im_rows]
            alphas_transposed = list(zip(*alphas))
            for row in alphas:
                if any(row):
                    break
                top += 1
            for row in reversed(alphas):
                if any(row):
                    break
                bottom -= 1
            for row in alphas_transposed:
                if any(row):
                    break
                left += 1
            for row in list(zip(*alphas_transposed))[::-1]:
                if any(row):
                    break
                right -= 1

        self.x = left
        self.y = top
        self.w = right - left
        self.h = bottom - top

    def row_size_bytes(self):
        """
        Return the length of the bitmap's row in bytes.

        On b/w, row lengths are rounded up to the nearest word, padding up to
        3 empty bytes per row.
        On color, row lengths are rounded up to the nearest byte
        """
        if self.bitmap_format == FORMAT_COLOR_RAW:
            return self.w
        elif self.bitmap_format == FORMAT_COLOR:
            # adds (8 / bitdepth) - 1 to round up (ceil) to the next nearest byte
            return (self.w + ((8 // self.bitdepth) - 1)) // (8 // self.bitdepth)
        else:
            row_size_padded_words = (self.w + 31) // 32
            return row_size_padded_words * 4

    def info_flags(self):
        """Returns the type and version of bitmap."""
        format_value = bitdepth_dict[self.bitdepth]
        return self.version << 12 | format_value << 1

    def pbi_header(self):
        return struct.pack(
            "<HHhhhh",
            self.row_size_bytes(),
            self.info_flags(),
            self.x,
            self.y,
            self.w,
            self.h,
        )

    def image_bits_bw(self):
        """
        Return a raw b/w bitmap capable of being rendered using Pebble's bitblt graphics routines.

        The returned bitmap will always be y * row_size_bytes large.
        """

        def get_monochrome_value_for_pixel(r, g, b, a):
            if a < 127:
                return self.color_map["transparent"]
            if ((r + g + b) / 3) < 127:
                return self.color_map["black"]
            return self.color_map["white"]

        cache = {}
        out_pixels = []
        row_size_words = self.row_size_bytes() // 4
        x_max = self._im_size[0]

        for row in range(self.y, self.y + self.h):
            values = self._convert_row(
                self._im_rows[row], get_monochrome_value_for_pixel, cache, 0, x_max
            )
            for column_word in range(row_size_words):
                x_offset = self.x + column_word * 32
                word = 0
                for column, value in enumerate(
                    values[x_offset : min(x_offset + 32, x_max)]
                ):
                    word |= value << column
                out_pixels.append(struct.pack("<I", word))

        return b"".join(out_pixels)

    def image_bits_color(self):
        """
        Return a raw color bitmap capable of being rendered using Pebble's bitblt graphics routines.
        """

        if self.bitmap_format == FORMAT_COLOR_RAW:
            self.bitdepth = 8  # forced to 8-bit depth for color_raw, no palette
            rows = self._argb8_rows()
        else:
            rows = self.generate_palette()

        assert self.bitdepth is not None
        if self.bitdepth == 8:
            return b"".join(bytes(row) for row in rows)

        # all palettized color bitdepths (1, 2, 4): each pixel is its color's
        # index in the palette, packed from the most significant bits
        indices = {}
        for index, color in enumerate(self.palette):
            indices.setdefault(color, index)
        per_byte = 8 // self.bitdepth
        out_pixels = []
        for row in rows:
            for start in range(0, len(row), per_byte):
                packed_value = 0
                for count, color in enumerate(row[start : start + per_byte]):
                    packed_value |= indices[color] << (
                        self.bitdepth * (per_byte - 1 - count)
                    )
                out_pixels.append(packed_value)

        return bytes(out_pixels)

    def image_bits(self):
        if self.bitmap_format == FORMAT_COLOR or self.bitmap_format == FORMAT_COLOR_RAW:
            return self.image_bits_color()
        else:
            return self.image_bits_bw()

    def header(self):
        f = StringIO()
        f.write("// GBitmap + pixel data generated by bitmapgen.py:\n\n")
        bytes = self.image_bits()
        bytes_var_name = f"s_{self.name}_pixels"
        generate_c_byte_array.write(f, bytes, bytes_var_name)
        f.write(f"static const GBitmap s_{self.name}_bitmap = {{\n")
        f.write(f"  .addr = (void*) &{bytes_var_name},\n")
        f.write(f"  .row_size_bytes = {self.row_size_bytes()},\n")
        f.write(f"  .info_flags = 0x{self.info_flags():02x},\n")
        f.write("  .bounds = {\n")
        f.write(f"    .origin = {{ .x = {self.x}, .y = {self.y} }},\n")
        f.write(f"    .size = {{ .w = {self.w}, .h = {self.h} }},\n")
        f.write("  },\n")
        f.write("};\n\n")
        return f.getvalue()

    def convert_to_h(self, header_file=None):
        to_file = (
            header_file if header_file else (os.path.splitext(self.path)[0] + ".h")
        )
        with open(to_file, "w") as f:
            f.write(self.header())
        return to_file

    def convert_to_pbi(self):
        image_data = self.image_bits()  # compute before generating header

        pbi_bits = self.pbi_header()
        pbi_bits += image_data
        if self.palette and self.bitdepth < 8:
            # write out palette, padded to the bitdepth
            for i in range(2**self.bitdepth):
                value = 0
                if i < len(self.palette):
                    value = self.palette[i]
                pbi_bits += struct.pack("B", value)

        return pbi_bits

    def convert_to_pbi_file(self, pbi_file=None):
        to_file = pbi_file if pbi_file else (os.path.splitext(self.path)[0] + ".pbi")

        with open(to_file, "wb") as f:
            f.write(self.convert_to_pbi())

        return to_file

    def generate_palette(self):
        """Set the palette and bitdepth, and return the ARGB8 colors of the
        bitmap, row by row."""
        rows = self._argb8_rows()

        # The set is built from the colors in the order they first appear,
        # one at a time, as it always was: that decides the palette's order.
        # A set made from a dict would be sized up front and could differ.
        colors = {}
        for row in rows:
            colors.update(dict.fromkeys(row))
        self.palette = list(set(list(colors)))  # noqa: C414

        # get the bitdepth for the number of colors
        min_bitdepth = num_colors_to_bitdepth(len(self.palette))
        if self.bitdepth is None:
            self.bitdepth = min_bitdepth
        if self.bitdepth < min_bitdepth:
            raise RuntimeError(
                f"Required bitdepth {self.bitdepth} is lower than required depth {min_bitdepth}."
            )

        self.palette.extend([0] * (self.bitdepth - len(self.palette)))
        return rows


def cmd_pbi(args):
    pb = PebbleBitmap(
        args.input_png,
        bitmap_format=args.format,
        color_reduction_method=args.color_reduction_method,
        crop=not args.disable_crop,
    )
    pb.convert_to_pbi_file(args.output_pbi)


def cmd_header(args):
    pb = PebbleBitmap(
        args.input_png,
        bitmap_format=args.format,
        color_reduction_method=args.color_reduction_method,
        crop=not args.disable_crop,
    )
    print(pb.header())


def cmd_white_trans_pbi(args):
    pb = PebbleBitmap(args.input_png, WHITE_COLOR_MAP, crop=not args.disable_crop)
    pb.convert_to_pbi_file(args.output_pbi)


def cmd_black_trans_pbi(args):
    pb = PebbleBitmap(args.input_png, BLACK_COLOR_MAP, crop=not args.disable_crop)
    pb.convert_to_pbi_file(args.output_pbi)


def process_all_bitmaps():
    directory = "bitmaps"
    paths = []
    for _, _, filenames in os.walk(directory):
        for filename in filenames:
            if os.path.splitext(filename)[1] == ".png":
                paths.append(os.path.join(directory, filename))

    header_paths = []
    for path in paths:
        b = PebbleBitmap(path)
        b.convert_to_pbi_file()
        to_file = b.convert_to_h()
        header_paths.append(os.path.basename(to_file))

    with open(os.path.join(directory, "bitmaps.h"), "w") as f:
        print("#pragma once", file=f)
        for h in header_paths:
            print(f'#include "{h}"', file=f)


def grouper(iterable, n, fillvalue=None):
    from itertools import zip_longest

    args = [iter(iterable)] * n
    return zip_longest(*args, fillvalue=fillvalue)


def process_cmd_line_args():
    parser = argparse.ArgumentParser(
        description="Generate pebble-usable files from png images"
    )

    parser_parent = argparse.ArgumentParser(add_help=False)
    parser_parent.add_argument(
        "--disable_crop",
        required=False,
        action="store_true",
        help="Disable transparent region cropping for PBI output",
    )
    parser_parent.add_argument(
        "--color_reduction_method",
        metavar="method",
        required=False,
        nargs=1,
        default=NEAREST,
        choices=COLOR_REDUCTION_CHOICES,
        help="Method used to convert colors to Pebble's color palette, "
        f"options are [{NEAREST}, {TRUNCATE}]",
    )

    subparsers = parser.add_subparsers(help="commands", dest="which")

    bitmap_format = {
        "dest": "format",
        "metavar": "BITMAP_FORMAT",
        "choices": FORMAT_CHOICES,
        "nargs": "?",
        "default": DEFAULT_FORMAT,
        "help": "resulting GBitmap format",
    }
    input_png = {
        "dest": "input_png",
        "metavar": "INPUT_PNG",
        "help": "The png image to process",
    }
    output_pbi = {
        "dest": "output_pbi",
        "metavar": "OUTPUT_PBI",
        "help": "The pbi output file",
    }

    pbi_parser = subparsers.add_parser(
        "pbi", parents=[parser_parent], help="make a .pbi (pebble binary image) file"
    )

    for arg in [bitmap_format, input_png, output_pbi]:
        pbi_parser.add_argument(**arg)
    pbi_parser.set_defaults(func=cmd_pbi)

    h_parser = subparsers.add_parser(
        "header", parents=[parser_parent], help="make a .h file"
    )
    for arg in [bitmap_format, input_png]:
        h_parser.add_argument(**arg)
    h_parser.set_defaults(func=cmd_header)

    white_pbi_parser = subparsers.add_parser(
        "white_trans_pbi",
        parents=[parser_parent],
        help="make a .pbi (pebble binary image) file for a white transparency layer",
    )
    for arg in [input_png, output_pbi]:
        white_pbi_parser.add_argument(**arg)
    white_pbi_parser.set_defaults(func=cmd_white_trans_pbi)

    black_pbi_parser = subparsers.add_parser(
        "black_trans_pbi",
        parents=[parser_parent],
        help="make a .pbi (pebble binary image) file for a black transparency layer",
    )
    for arg in [input_png, output_pbi]:
        black_pbi_parser.add_argument(**arg)
    black_pbi_parser.set_defaults(func=cmd_black_trans_pbi)

    args = parser.parse_args()
    args.func(args)


def main():
    if len(sys.argv) < 2:
        # process everything in the  bitmaps folder
        process_all_bitmaps()
    else:
        # process an individual file
        process_cmd_line_args()


if __name__ == "__main__":
    main()
