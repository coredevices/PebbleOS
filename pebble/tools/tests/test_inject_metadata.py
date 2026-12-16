# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "sdk" / "tools"))

import inject_metadata
import stm32_crc


class TestInjectMetadata(unittest.TestCase):
    def inject(
        self,
        load_size,
        virtual_size,
        version=(0x10, 1),
        max_binary_size=0x20000,
        symbols="000000b0 T main\n",
        relocs=(
            "Relocation section '.rel.data' contains 1 entry:\n"
            "Offset Info Type\n000000b8 00000002 R_ARM_ABS32\n"
            "000000bc 00000026 R_ARM_TARGET1\n000000c0 0000000a R_ARM_THM_CALL\n\n"
        ),
        sections="",
        elf_symbols="",
        got=b"",
        expected=(0xB8, 0xBC),
        **abi,
    ):
        image = bytearray(load_size)
        image[:8] = b"PBLAPP\0\0"
        struct.pack_into("<BB", image, 8, *version)
        image[0x82:0x84] = b"\xaa\x55"
        note = struct.pack("<III4s20s", 4, 20, 3, b"GNU\0", bytes(range(20)))
        image[0x84 : 0x84 + len(note)] = note

        def popen(command, **kwargs):
            if isinstance(command, list) and command[0].endswith("nm"):
                output = symbols + "000000b4 D pbl_table_addr\n"
            elif isinstance(command, str):
                output = (
                    f"  [ 5] .bss NOBITS {load_size:08x} 000000 "
                    f"{virtual_size - load_size:06x} 00 WA 0 0 4\n"
                )
            elif command[1] == "-rW":
                output = relocs
            elif command[1] == "-SW":
                # What is loaded, and what is not. A section of relocations
                # says which section it is about (the column before last).
                output = (
                    "  [ 0]                   NULL            00000000 000000 000000 00      0   0  0\n"
                    "  [ 2] .text PROGBITS 00000084 008084 0006be 00 AX 0 0 4\n"
                    "  [ 3] .rel.text REL 00000000 00b66c 0004d0 08 I 23 2 4\n"
                    "  [ 4] .data PROGBITS 00000744 008744 000004 00 WA 0 0 4\n"
                    "  [ 5] .names PROGBITS 00000748 008748 000004 00 WA 0 0 4\n"
                    "  [ 6] .rel.data REL 00000000 00b66c 0004d0 08 I 23 4 4\n"
                    "  [ 7] .rel.names REL 00000000 00b66c 0004d0 08 I 23 5 4\n"
                    "  [ 9] .debug_info PROGBITS 00000000 00c000 000100 00 0 0 1\n"
                    "  [10] .rel.debug_info REL 00000000 00b66c 0004d0 08 I 23 9 4\n"
                    "  [11] .rela.text RELA 00000000 00b66c 0004d0 0c I 23 2 4\n"
                    "  [12] .rela.data RELA 00000000 00b66c 0004d0 0c I 23 4 4\n"
                    "  [13] .rela.debug_info RELA 00000000 00b66c 0004d0 0c I 23 9 4\n"
                    "  [14] .retained PROGBITS 00000f00 008f00 000004 00 WA 0 0 4\n"
                    "  [15] .rel.retained REL 00000000 00b66c 000008 08 I 23 14 4\n"
                    "  [16] addresses PROGBITS 00000f04 008f04 000004 00 WA 0 0 4\n"
                    "  [19] .app's names PROGBITS 00000f08 008f08 000004 00 WA 0 0 4\n"
                    "  [20] .rel.app's names REL 00000000 00b66c 000008 08 I 23 19 4\n"
                    "  [17] .reladdresses REL 00000000 00b66c 000008 08 I 23 16 4\n"
                    f"  [18] .got PROGBITS 00000200 000000 {len(got):06x} 04 WA 0 0 4\n"
                    + sections
                )
            elif command[1] == "-sW":
                output = (
                    "Symbol table '.symtab' contains 6 entries:\n"
                    "   Num:    Value  Size Type    Bind   Vis      Ndx Name\n"
                    "     0: 00000000     0 NOTYPE  LOCAL  DEFAULT  UND \n"
                    "     1: 00000154     0 NOTYPE  LOCAL  DEFAULT    2 .LC3\n"
                    "     2: 00000000     0 NOTYPE  WEAK   DEFAULT  UND absent\n"
                    "     4: 00000000     0 NOTYPE  WEAK   DEFAULT [VARIANT_CC]  UND other\n"
                    "     5: 00000040     0 NOTYPE  GLOBAL DEFAULT  ABS marker\n"
                    "     3: 00000000   130 OBJECT  GLOBAL DEFAULT    1 __pbl_app_info\n"
                    + elf_symbols
                )
            else:
                output = ""
            return Mock(communicate=Mock(return_value=(output.encode(), b"")))

        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / "app.bin"
            binary.write_bytes(image)
            elf = Path(directory) / "app.elf"
            elf.write_bytes(got)
            with patch.object(inject_metadata, "Popen", side_effect=popen):
                inject_metadata.inject_metadata(
                    str(binary),
                    str(elf),
                    None,
                    0,
                    max_binary_size=max_binary_size,
                    **abi,
                )
            result = binary.read_bytes()

        self.assertEqual(result[0x84 : 0x84 + len(note)], note)
        self.assertEqual(
            result[load_size:], struct.pack(f"<{len(expected)}I", *expected)
        )
        self.assertEqual(
            struct.unpack_from("<I", result, 0x14)[0],
            stm32_crc.crc32(result[0x82:load_size]),
        )
        return result

    def test_relocations_of_a_section_of_the_apps_own(self):
        # Loaded as the others are, wherever the linker put it
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.rel.data' contains 1 entry:\n"
                "Offset Info Type\n000000b8 00000002 R_ARM_ABS32\n\n"
                "Relocation section '.rel.names' contains 1 entry:\n"
                "Offset Info Type\n000000bc 00000002 R_ARM_ABS32\n\n"
                "Relocation section '.rel.debug_info' contains 1 entry:\n"
                "Offset Info Type\n000000d0 00000002 R_ARM_ABS32\n"
            ),
        )

    def test_a_section_is_found_by_its_header(self):
        # Not by its name, which may begin as the kind of relocations ends
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.reladdresses' contains 1 entry:\n"
                "Offset Info Type\n00000f04 00000002 R_ARM_ABS32\n\n"
                "Relocation section '.rel.app's names' at offset 0x4df0 contains 1 entry:\n"
                "Offset Info Type\n00000f08 00000002 R_ARM_ABS32\n"
            ),
            expected=(0xF04, 0xF08),
        )

    def test_no_relocations_of_what_the_binary_is_made_without(self):
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.rel.data' contains 1 entry:\n"
                "Offset Info Type\n000000b8 00000002 R_ARM_ABS32\n\n"
                "Relocation section '.rel.retained' contains 1 entry:\n"
                "Offset Info Type\n00000f00 00000002 R_ARM_ABS32\n"
            ),
            expected=(0xB8,),
        )

    def test_a_relocation_outside_of_the_binary_is_refused(self):
        with self.assertRaisesRegex(RuntimeError, "at 0xffe, which is outside"):
            self.inject(
                0x1000,
                0x1000,
                relocs=(
                    "Relocation section '.rel.data' contains 1 entry:\n"
                    "Offset Info Type\n00000ffe 00000002 R_ARM_ABS32\n"
                ),
            )

    def test_a_pointer_to_what_nothing_defines_stays_null(self):
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.rel.data' contains 2 entries:\n"
                "Offset Info Type Sym. Value Symbol's Name\n"
                "000000b8 00000102 R_ARM_ABS32 00000154 .LC3\n"
                "000000bc 00000202 R_ARM_ABS32 00000000 absent\n"
                "000000c0 00000302 R_ARM_ABS32 00000000 __pbl_app_info\n"
                "000000c4 00000402 R_ARM_ABS32 00000000 other\n"
                "000000c8 00000502 R_ARM_ABS32 00000040 marker\n"
            ),
            expected=(0xB8, 0xC0),
        )

    GOT = struct.pack("<3I", 0x154, 0, 0x158)

    def test_an_address_of_what_nothing_defines_stays_null(self):
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.rel.text' contains 2 entries:\n"
                "Offset Info Type Sym. Value Symbol's Name\n"
                "000000b8 00000102 R_ARM_ABS32 00000154 .LC3\n"
                "000000c4 0000021a R_ARM_GOT_BREL 00000000 absent\n"
            ),
            got=self.GOT,
            expected=(0xB8, 0x200, 0x208),
        )

    def test_an_address_of_where_the_binary_begins_is_moved(self):
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.rel.text' contains 2 entries:\n"
                "Offset Info Type Sym. Value Symbol's Name\n"
                "000000b8 00000102 R_ARM_ABS32 00000154 .LC3\n"
                "000000c4 0000031a R_ARM_GOT_BREL 00000000 __pbl_app_info\n"
            ),
            got=self.GOT,
            expected=(0xB8, 0x200, 0x204, 0x208),
        )

    def test_an_address_of_a_value_is_refused(self):
        with self.assertRaisesRegex(RuntimeError, "marker, which is a value"):
            self.inject(
                0x1000,
                0x1000,
                relocs=(
                    "Relocation section '.rel.text' contains 1 entry:\n"
                    "Offset Info Type Sym. Value Symbol's Name\n"
                    "000000c4 0000051a R_ARM_GOT_BREL 00000040 marker\n"
                ),
                got=self.GOT,
            )

    def test_addresses_that_cannot_be_told_apart_are_refused(self):
        with self.assertRaisesRegex(RuntimeError, "__pbl_app_info.*absent"):
            self.inject(
                0x1000,
                0x1000,
                relocs=(
                    "Relocation section '.rel.text' contains 2 entries:\n"
                    "Offset Info Type Sym. Value Symbol's Name\n"
                    "000000c4 0000021a R_ARM_GOT_BREL 00000000 absent\n"
                    "000000c8 0000031a R_ARM_GOT_BREL 00000000 __pbl_app_info\n"
                ),
                got=self.GOT,
            )

    def test_relocations_of_another_abi(self):
        # Its own relocations, in the sections its toolchain names them by.
        self.inject(
            0x1000,
            0x1000,
            relocs=(
                "Relocation section '.rela.text' contains 2 entries:\n"
                "Offset Info Type Sym. Value Symbol's Name + Addend\n"
                "000000b8 00000101 R_RISCV_32 00000154 .LC3 + 0\n"
                "000000c4 00000117 R_RISCV_PCREL_HI20 00000154 .LC3 + 0\n\n"
                "Relocation section '.rela.data' contains 1 entry:\n"
                "Offset Info Type Sym. Value Symbol's Name + Addend\n"
                "000000bc 00000101 R_RISCV_32 0000003a handler + 0\n\n"
                "Relocation section '.rela.debug_info' contains 1 entry:\n"
                "Offset Info Type Sym. Value Symbol's Name + Addend\n"
                "000000d0 00000101 R_RISCV_32 0000003a handler + 0\n"
            ),
            relocations=("R_RISCV_32",),
            relative=("R_RISCV_PCREL_HI20",),
        )

    def test_unknown_relocation_is_refused(self):
        # Only what is known to need nothing is let through.
        relocs = (
            "Relocation section '.rela.text' contains 1 entry:\n"
            "Offset Info Type Sym. Value Symbol's Name + Addend\n"
            "000000b8 0000011a R_RISCV_TPREL_HI20 00000154 s_count + 0\n"
        )
        with self.assertRaisesRegex(RuntimeError, "R_RISCV_TPREL_HI20"):
            self.inject(
                0x1000,
                0x1000,
                relocs=relocs,
                relocations=("R_RISCV_32",),
                relative=("R_RISCV_PCREL_HI20",),
            )

    def test_code_that_cannot_be_moved(self):
        with self.assertRaisesRegex(RuntimeError, "R_RISCV_HI20 to s_count"):
            self.inject(
                0x1000,
                0x1000,
                relocs=(
                    "Relocation section '.rela.text' contains 1 entry:\n"
                    "Offset Info Type Sym. Value Symbol's Name + Addend\n"
                    "000000b8 0000011a R_RISCV_HI20 00000154 s_count + 0\n"
                ),
                relocations=("R_RISCV_32",),
                relative=("R_RISCV_PCREL_HI20",),
            )

    def test_wide_load_size_boundary(self):
        for load_size in (0xFFFF, 0x10000):
            with self.subTest(load_size=load_size):
                result = self.inject(load_size, 0x18000)
                self.assertEqual(
                    struct.unpack_from("<H", result, 0xE)[0], load_size & 0xFFFF
                )
                self.assertEqual(result[0x82], load_size >> 16)

    def test_wide_virtual_size_boundary_with_small_image(self):
        for virtual_size in (0xFFFF, 0x10000):
            with self.subTest(virtual_size=virtual_size):
                result = self.inject(0x1000, virtual_size)
                self.assertEqual(
                    struct.unpack_from("<H", result, 0x80)[0], virtual_size & 0xFFFF
                )
                self.assertEqual(result[0x82], 0)
                self.assertEqual(result[0x83], virtual_size >> 16)

    def test_old_header_preserves_padding_at_16_bit_limit(self):
        result = self.inject(0xFFFF, 0xFFFF, version=(0x10, 0))
        self.assertEqual(result[0x82:0x84], b"\xaa\x55")
        self.assertEqual(struct.unpack_from("<H", result, 0xE)[0], 0xFFFF)
        self.assertEqual(struct.unpack_from("<H", result, 0x80)[0], 0xFFFF)

    def test_old_header_rejects_wide_load_size(self):
        with self.assertRaisesRegex(RuntimeError, "load_size in 16 bits"):
            self.inject(0x10000, 0x10000, version=(0x10, 0))

    def test_old_header_rejects_wide_virtual_size(self):
        with self.assertRaisesRegex(RuntimeError, "virtual_size in 16 bits"):
            self.inject(0x1000, 0x10000, version=(0x10, 0))

    def test_relocations_must_fit_platform_limit(self):
        with self.assertRaisesRegex(RuntimeError, "App image size"):
            self.inject(0x10000, 0x10000, max_binary_size=0x10000)

    def test_entry_point_is_pbl_process_entry(self):
        result = self.inject(
            0x1000, 0x1000, symbols="000000b0 T main\n000000c4 T pbl_process_entry\n"
        )
        self.assertEqual(struct.unpack_from("<I", result, 0x10)[0], 0xC4)

    def test_entry_point_falls_back_to_main(self):
        result = self.inject(
            0x1000, 0x1000, symbols="000000b0 T main\n         U pbl_process_entry\n"
        )
        self.assertEqual(struct.unpack_from("<I", result, 0x10)[0], 0xB0)

    def test_missing_main_is_rejected(self):
        with self.assertRaisesRegex(RuntimeError, "Missing app entry point"):
            self.inject(0x1000, 0x1000, symbols="000000c4 T pbl_process_entry\n")


if __name__ == "__main__":
    unittest.main()
