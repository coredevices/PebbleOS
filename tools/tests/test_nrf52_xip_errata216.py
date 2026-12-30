# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import glob
import os
import shutil
import subprocess
import sys
import tempfile

import pytest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools", "cmake"))

from nrf52_xip_errata216 import transform_asm, widen_cbz_lines


def _find_assembler() -> str | None:
    cross = os.environ.get("CROSS_COMPILE", "")
    if cross:
        cand = cross + "as"
        if os.path.isfile(cand):
            return cand
    found = shutil.which("arm-pebbleos-eabi-as") or shutil.which("arm-none-eabi-as")
    if found:
        return found
    for match in sorted(glob.glob(os.path.expanduser("~/pebbleos-sdk-*/arm-pebbleos-eabi/bin/arm-pebbleos-eabi-as"))):
        if os.path.isfile(match):
            return match
    return None


def _assemble_check(asm_body: str) -> None:
    as_exe = _find_assembler()
    if as_exe is None:
        pytest.skip("ARM assembler not found in PATH or CROSS_COMPILE")
    full = ".syntax unified\n.thumb\n.cpu cortex-m4\n.fpu fpv4-sp-d16\n.text\n" + asm_body
    with tempfile.NamedTemporaryFile("w", suffix=".s", delete=False) as sf:
        sf.write(full)
        s_path = sf.name
    o_path = s_path + ".o"
    try:
        res = subprocess.run([as_exe, "-o", o_path, s_path], check=False, capture_output=True, text=True)
        assert res.returncode == 0, f"as failed:\n{res.stderr}\n---\n{full}"
    finally:
        for p in (s_path, o_path):
            if os.path.exists(p):
                os.unlink(p)


def test_stack_loads_and_pop_skipped():
    src = "\tldr\tr3, [sp, #8]\n\tpop\t{r4, pc}\n"
    out, count = transform_asm(src)
    assert count == 0
    assert out == src


def test_rodata_section_not_rewritten():
    src = "\t.section .rodata\n\tldr\tr3, [r4]\n\t.text\n\tldr\tr3, [r4]\n\tcmp\tr3, #0\n"
    out, count = transform_asm(src)
    assert count == 1
    assert "__xip_v_ldr" in out


def test_single_ldr_dead_apsr_no_save():
    src = "\tldr\tr3, [r4, #8]\n\tcmp\tr3, #0\n"
    out, count = transform_asm(src)
    assert count == 1
    assert "mrs" not in out
    assert "\ttst.w\tr4, #0x10000000\n" in out
    assert "\tbl\t__xip_v_ldr\n" in out
    assert "\taddw\tr0, r4, #8\n" in out
    _assemble_check(out)


def test_single_ldr_live_apsr_preserves_flags():
    src = "\tcmp\tr5, #0\n\tldr\tr3, [r4, #8]\n\tbeq\t.Ldone\n.Ldone:\n"
    out, count = transform_asm(src)
    assert count == 1
    assert "\tmrs\t" in out
    assert "\tmsr\tapsr_nzcvqg," in out
    # Scratch register must not alias r3 or r4.
    assert "\tmrs\tr2, apsr\n" in out
    _assemble_check(out)


def test_single_ldr_r0_ip_lr_aliasing():
    src = (
        "\tldr\tr0, [r0, #0]\n"
        "\tldr\tip, [ip, #-4]\n"
        "\tldrb\tlr, [r0, #12]\n"
        "\tldrsb\tr2, [lr, #1]\n"
        "\tldrh\tr0, [r3, #6]\n"
        "\tldrsh\tr1, [r2, #2]\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 6
    assert "\tstr\tr0, [sp, #0]\n" in out
    assert "\tstr\tr0, [sp, #4]\n" in out
    assert "\tstr\tr0, [sp, #8]\n" in out
    for v in ("__xip_v_ldr", "__xip_v_ldrb", "__xip_v_ldrsb", "__xip_v_ldrh", "__xip_v_ldrsh"):
        assert f"\tbl\t{v}\n" in out
    _assemble_check(out)


def test_pre_and_post_index_writeback():
    src = (
        "\tldr\tr2, [r3, #4]!\n"
        "\tldrb\tr2, [r0], #1\n"
        "\tldr\tr4, [ip, #-8]!\n"
        "\tldr\tr5, [r6], #-4\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 4
    assert "\taddw\tr0, r3, #4\n\tmov\tr3, r0\n" in out
    assert "\taddw\tip, r0, #1\n\tstr\tip, [sp, #0]\n" in out
    assert "\tsubw\tr0, ip, #8\n\tstr\tr0, [sp, #4]\n" in out
    assert "\tsubw\tr6, r6, #4\n" in out
    _assemble_check(out)


def test_register_indexed_loads():
    src = (
        "\tldr\tr3, [r2, r3, lsl #2]\n"
        "\tldrb\tr1, [r4, r5]\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 2
    assert "\tadd.w\tr0, r2, r3, lsl #2\n" in out
    # Unshifted [r4, r5] tests both registers for XIP bit 28.
    assert "\ttst.w\tr4, #0x10000000\n" in out
    assert "\ttst.w\tr5, #0x10000000\n" in out
    _assemble_check(out)


def test_ldrd_three_and_two_operand_forms():
    src = (
        "\tldrd\tr2, r3, [r4, #8]\n"
        "\tldrd\tr0, [r3]\n"
        "\tldrd\tr1, r0, [r0, #8]!\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 3
    assert out.count("\tbl\t__xip_v_ldrd\n") == 3
    _assemble_check(out)


def test_ldm_ia_and_db_with_and_without_writeback():
    src = (
        "\tldmia\tr3!, {r0, r1, r2}\n"
        "\tldmia\tr4, {r5, r6, r7}\n"
        "\tldmdb\tr0!, {r4, r5}\n"
        "\tldmia\tr2!, {r4}\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 4
    assert out.count("\tbl\t__xip_v_ldm\n") == 4
    assert "\tldmia.w\tsp!, {r0, r1, r2}\n" in out
    # ldmdb r0!, {r4, r5}: must subtract 8 once (r0 -> [sp, #0]), never twice.
    assert "\tsubw\tr0, r0, #8\n\tstr\tr0, [sp, #0]\n" in out
    # Single-register ldm uses ldr [sp], #4 instead of ldmia.w sp!, {r4}.
    assert "\tldr\tr4, [sp], #4\n" in out
    _assemble_check(out)


def test_vldr_single_and_double():
    src = "\tvldr.32\ts0, [r3, #4]\n\tvldr.64\td2, [r4, #8]\n\tbx\tlr\n"
    out, count = transform_asm(src)
    assert count == 2
    assert "\tvmov\ts0, r0\n" in out
    assert "\tvmov\td2, r0, r1\n" in out
    _assemble_check(out)


def test_it_block_expansion_with_debug_labels_and_else():
    src = (
        "\tcmp\tr0, #0\n"
        "\tite\thi\n"
        ".LVL1:\n"
        "\tldrhi\tr2, [r5, #164]\n"
        ".LVL2:\n"
        "\tldrls\tr2, [r5, #152]\n"
        "\titt\tge\n"
        "\tldrge\tr3, [r4]\n"
        "\tstrge\tr3, [r0, #12]\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 3
    assert "\tbls\t.Lxip_sk_0\n" in out
    assert "\tbhi\t.Lxip_sk_1\n" in out
    assert "\tit\tge\n\tstrge\tr3, [r0, #12]\n" in out
    _assemble_check(out)


def test_widen_cbz_lines_preserves_flags():
    src = "\tldr\tr6, [r3, #8]\n\tcbz\tr6, .L30\t@ comment\n\tcbnz\tr2, .L31\n"
    widened, changed = widen_cbz_lines(src, {2, 3})
    assert changed
    assert "cmp" not in widened
    assert "\tcbnz\tr6, .Le216_cbz_0\n\tb.w\t.L30\n.Le216_cbz_0:\n" in widened
    assert "\tcbz\tr2, .Le216_cbz_1\n\tb.w\t.L31\n.Le216_cbz_1:\n" in widened


@pytest.mark.parametrize("cond", ["eq", "ne", "lt", "ge", "hi", "ls"])
def test_it_block_single_ldm(cond):
    src = f"\tit\t{cond}\n\tldm{cond}\tr3, {{r0, r1, r2, r3}}\n\tbx\tlr\n"
    out, count = transform_asm(src)
    assert count == 1
    assert "\tbl\t__xip_v_ldm\n" in out
    _assemble_check(out)


def test_it_block_conditional_vldr_with_size_suffix():
    src = (
        "\tcmp\tr0, #0\n"
        "\tit\teq\n"
        "\tvldreq.32\ts0, [r2]\n"
        "\tite\tne\n"
        "\tvldrne.64\td0, [r3, #8]\n"
        "\tvldreq.32\ts1, [r4, #4]\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 3
    assert "vldreq" not in out
    assert "vldrne" not in out
    assert "\tvldr.32\ts0, [r2]\n" in out
    assert "\tvldr.64\td0, [r3, #8]\n" in out
    assert "\tvldr.32\ts1, [r4, #4]\n" in out
    _assemble_check(out)


def test_rrx_shifter_operand_preserves_apsr():
    src1 = "\tldr\tr3, [r4]\n\tmov\tr0, r1, rrx\n\tcmp\tr0, #0\n"
    out1, count1 = transform_asm(src1)
    assert count1 == 1
    assert "\tmrs\t" in out1
    _assemble_check(out1)

    src2 = "\tldr\tr3, [r4]\n\tcmp\tr0, r1, rrx\n\tbeq\t.Ldone\n.Ldone:\n"
    out2, count2 = transform_asm(src2)
    assert count2 == 1
    assert "\tmrs\t" in out2
    _assemble_check(out2)


def test_numeric_hex_section_flags_and_unprivileged_skip():
    src = (
        '\t.section .rodata.foo,"0x2",%progbits\n'
        "\tldr\tr3, [r4]\n"
        '\t.section .text.prv_invoke_unprivileged,"0x20000006",%progbits\n'
        "\tldr\tr3, [r4]\n"
        '\t.section .text.bar,"0x20000006",%progbits\n'
        "\tldr\tr3, [r4]\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 1
    assert out.count("__xip_v_ldr") == 1


def test_vldm_ia_and_db_rewritten():
    src = (
        "\tvldmia\tr3!, {s0-s3}\n"
        "\tvldmdb\tr4!, {d0-d1}\n"
        "\tvldm\tr5, {d2}\n"
        "\tbx\tlr\n"
    )
    out, count = transform_asm(src)
    assert count == 3
    assert out.count("\tbl\t__xip_v_ldm\n") == 3
    assert "\tvldmia\tsp!, {s0-s3}\n" in out
    assert "\tvldmia\tsp!, {d0-d1}\n" in out
    assert "\tvldmia\tsp!, {d2}\n" in out
    _assemble_check(out)


def test_unrecognized_load_fails_closed():
    with pytest.raises(RuntimeError, match="Unrecognized load"):
        transform_asm("\tldr\tr0, [r1, r2, asr #2]\n")


def test_pc_relative_and_pc_target_loads_fail_closed():
    with pytest.raises(RuntimeError, match="Unsupported PC/SP"):
        transform_asm("\tldr\tr0, [pc, #8]\n")
    with pytest.raises(RuntimeError, match="Unsupported PC/SP"):
        transform_asm("\tldr\tpc, [r3, #4]\n")
    with pytest.raises(RuntimeError, match="Unsupported PC/SP"):
        transform_asm("\tldmia\tr3, {r0, pc}\n")


def test_sel_preserves_apsr_ge():
    src = "\tldr\tr3, [r4]\n\tsel\tr0, r1, r2\n\tcmp\tr0, #0\n"
    out, count = transform_asm(src)
    assert count == 1
    assert "\tmrs\t" in out
    assert "\tmsr\tapsr_nzcvqg," in out
    _assemble_check(out)


def test_cmp_before_sel_preserves_apsr_ge():
    src = "\tldr\tr3, [r4]\n\tcmp\tr3, #0\n\tsel\tr0, r1, r2\n\tbx\tlr\n"
    out, count = transform_asm(src)
    assert count == 1
    assert "\tmrs\t" in out
    assert "\tmsr\tapsr_nzcvqg," in out
    _assemble_check(out)
