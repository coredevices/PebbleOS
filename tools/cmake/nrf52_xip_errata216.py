#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
"""Assembler wrapper working around nRF52840 Erratum [216] (QSPI XIP race).

On nRF52840, simultaneous Cortex-M4 I-bus instruction fetches and D-bus data
loads targeting QSPI XIP (0x12000000..0x13ffffff) corrupt instruction or data
fetches. Placing `dsb` in XIP after an XIP load does not prevent the I-bus
prefetch of `dsb` itself from colliding with the load's D-bus read.

Combined with `-mpure-code -mlong-calls -fno-jump-tables` (which eliminates all
PC-relative literal loads, `ldr pc, [pc]` veneers, and `tbb`/`tbh` tables in
.alloy), this wrapper intercepts every non-stack register-indirect load in XIP
code:
  - Fast path (RAM 0x200xxxxx, internal flash 0x000xxxxx): bit 28 is clear
    (`tst.w rB, #0x10000000; beq.n .Lfast`), so the original load runs inline.
  - Slow path (QSPI XIP 0x12000000..0x13ffffff, or QEMU extflash 0x10000000+):
    calls a pure-code veneer (`__xip_v_*`) -> internal-flash helper (`__xip_*`)
    that drains with `dsb sy; isb`, performs the load while fetching
    instructions strictly from internal flash, and drains with `dsb sy` before
    returning to XIP.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile

CONDS = r"(?:eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)"
SINGLE_LDR_RE = re.compile(
    rf"^\s*(ldr(?:b|h|sb|sh)?)({CONDS})?(?:\.[wn])?\s+([^,\s]+)\s*,\s*(\[.+\].*)$",
    re.IGNORECASE,
)
LDRD_RE = re.compile(
    rf"^\s*ldrd({CONDS})?(?:\.[wn])?\s+([^,\s]+)(?:\s*,\s*([^,\s\[]+))?\s*,\s*(\[.+\].*)$",
    re.IGNORECASE,
)
LDM_RE = re.compile(
    rf"^\s*(ldm(?:ia|fd|db|ea)?)({CONDS})?(?:\.[wn])?\s+([^,\s!]+)(!?)\s*,\s*(\{{[^}}]+\}})$",
    re.IGNORECASE,
)
VLDR_RE = re.compile(
    rf"^\s*vldr({CONDS})?(?:\.(?:32|64|f32|f64))?\s+([sd]\d+)\s*,\s*(\[.+\])$",
    re.IGNORECASE,
)
VLDM_RE = re.compile(
    rf"^\s*(vldm(?:ia|db)?)({CONDS})?(?:\.(?:32|64))?\s+([^,\s!]+)(!?)\s*,\s*(\{{[^}}]+\}})$",
    re.IGNORECASE,
)
LOAD_MNEM_RE = re.compile(r"^\s*(?:ldr|ldm|vldr|vldm)[a-z0-9.]*\b", re.IGNORECASE)
IT_RE = re.compile(r"^\s*(it[te]{0,3})\s+([a-z]{2})\b", re.IGNORECASE)
DIRECTIVE_SKIP_RE = re.compile(
    r"^\s*(?:\.loc\b|\.cfi_|\.(?:file|syntax|thumb|code|fpu|eabi_attribute|ident|"
    r"size|type|global|globl|weak|local|hidden|internal|protected|thumb_func|"
    r"fnstart|fnend|save|pad|setfp|cantunwind|personality|handlerdata)\b|@|//|$)"
)
LABEL_RE = re.compile(r"^\s*[A-Za-z0-9_.$]+:\s*(?:@.*)?$")
COMMENT_RE = re.compile(r"@.*$")
REG_RE = re.compile(r"\b(r1[0-5]|r[0-9]|sp|lr|pc|sl|fp|ip)\b", re.IGNORECASE)
CBZ_RE = re.compile(r"^\s*(cbn?z)\s+(r[0-7])\s*,\s*(\S+)", re.IGNORECASE)
SHORT_B_RE = re.compile(rf"^\s*(b(?:{CONDS})?)\.n\s+(\S+)", re.IGNORECASE)
BRANCH_OOR_RE = re.compile(r":(\d+):\s*Error:\s*branch out of range")

# Unconditional instructions that overwrite all of N, Z, C, V without reading flags.
KILL_NZCV_RE = re.compile(
    r"^\s*(?:cmp|cmn|adds|subs|rsbs)(?:\.[wn])?\b",
    re.IGNORECASE,
)
# Calls overwrite all caller-saved APSR bits (NZCV, Q, GE).
KILL_ALL_APSR_RE = re.compile(r"^\s*(?:bl|blx)\b", re.IGNORECASE)
# Instructions that read APSR.GE or Q specifically (survive NZCV-only overwrites).
READ_GEQ_RE = re.compile(r"^\s*(?:sel|mrs)\b", re.IGNORECASE)
# Instructions that read APSR flags (or might, conservatively).
READ_APSR_RE = re.compile(
    rf"^\s*(?:it[te]{{0,3}}\b|b{CONDS}(?:\.[wn])?\b|adc|sbc|rrx|sel\b|mrs\b|"
    rf"[a-z]+(?:eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)(?:\.[wn])?\b)",
    re.IGNORECASE,
)
RRX_SHIFTER_RE = re.compile(r"\brrx\b", re.IGNORECASE)
CONTROL_FLOW_RE = re.compile(r"^\s*(?:b(?:\.[wn])?|bx|cbz|cbnz|tbb|tbh)\b", re.IGNORECASE)
RETURN_RE = re.compile(r"^\s*(?:bx\s+lr\b|pop(?:\.[wn])?\s+\{[^}]*\bpc\b)", re.IGNORECASE)

REG_ALIASES = {"sl": "r10", "fp": "r11", "ip": "r12", "sp": "r13", "lr": "r14", "pc": "r15"}
REG_CANON = {"r12": "ip", "r13": "sp", "r14": "lr", "r15": "pc"}
INV_COND = {
    "eq": "ne",
    "ne": "eq",
    "cs": "cc",
    "cc": "cs",
    "hs": "lo",
    "lo": "hs",
    "mi": "pl",
    "pl": "mi",
    "vs": "vc",
    "vc": "vs",
    "hi": "ls",
    "ls": "hi",
    "ge": "lt",
    "lt": "ge",
    "gt": "le",
    "le": "gt",
}
SCRATCH_CANDIDATES = [
    "r3",
    "r2",
    "r1",
    "r0",
    "r12",
    "r4",
    "r5",
    "r6",
    "r7",
    "r8",
    "r9",
    "r10",
    "r11",
]


def norm_reg(reg: str) -> str:
    r = reg.strip().lower()
    return REG_ALIASES.get(r, r)


def asm_reg(reg: str) -> str:
    return REG_CANON.get(reg, reg)


def reg_num(reg: str) -> int:
    r = norm_reg(reg)
    if not r.startswith("r") or not r[1:].isdigit():
        raise ValueError(f"Unexpected register: {reg}")
    return int(r[1:])


def expand_reg_list(braces_text: str) -> list[str]:
    inner = braces_text.strip()
    if inner.startswith("{") and inner.endswith("}"):
        inner = inner[1:-1]
    nums: set[int] = set()
    for part in inner.split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            a, b = [reg_num(x) for x in part.split("-", 1)]
            for k in range(a, b + 1):
                nums.add(k)
        else:
            nums.add(reg_num(part))
    return [f"r{k}" for k in sorted(nums)]


def vfp_reg_list_words(braces_text: str) -> int:
    """Count total 32-bit words transferred by a VFP register list (`{s0-s3}` or `{d0, d1}`)."""
    inner = braces_text.strip()
    if inner.startswith("{") and inner.endswith("}"):
        inner = inner[1:-1]
    words = 0
    for part in inner.split(","):
        part = part.strip().lower()
        if not part:
            continue
        if "-" in part:
            a, b = [x.strip() for x in part.split("-", 1)]
            if a[0] != b[0] or a[0] not in ("s", "d"):
                raise ValueError(f"Unexpected VFP register range: {part}")
            n_regs = int(b[1:]) - int(a[1:]) + 1
            words += n_regs * (2 if a[0] == "d" else 1)
        else:
            if part[0] not in ("s", "d"):
                raise ValueError(f"Unexpected VFP register: {part}")
            words += 2 if part[0] == "d" else 1
    return words


def is_skip_line(line: str) -> bool:
    return bool(DIRECTIVE_SKIP_RE.match(line))


def strip_cond_from_insn(line: str, cond: str) -> str:
    """Remove trailing condition code `cond` from the mnemonic of an IT-block instruction."""
    m = re.match(r"^(\s*)([a-z0-9]+)((?:\.[a-z0-9]+)*)(\s+.*)$", line, re.IGNORECASE | re.DOTALL)
    if not m:
        return line
    ws, mnem, suffix, rest = m.groups()
    if mnem.lower().endswith(cond.lower()):
        mnem = mnem[: -len(cond)]
    return f"{ws}{mnem}{suffix or ''}{rest}"


def parse_addr_expr(expr: str) -> dict | None:
    """Parse ARM memory operand into structured addressing mode."""
    s = expr.strip()
    # Post-indexed: [rB], #imm
    m = re.match(r"^\[\s*([a-z0-9]+)\s*\]\s*,\s*#(-?(?:0x[0-9a-f]+|\d+))$", s, re.IGNORECASE)
    if m:
        return {
            "kind": "post_imm",
            "base": norm_reg(m.group(1)),
            "imm": int(m.group(2), 0),
        }
    # Pre-indexed or offset imm: [rB] or [rB, #imm](!)
    m = re.match(
        r"^\[\s*([a-z0-9]+)(?:\s*,\s*#(-?(?:0x[0-9a-f]+|\d+)))?\s*\](!?)$",
        s,
        re.IGNORECASE,
    )
    if m:
        imm = int(m.group(2), 0) if m.group(2) is not None else 0
        wb = bool(m.group(3))
        return {
            "kind": "pre_imm" if wb else "imm",
            "base": norm_reg(m.group(1)),
            "imm": imm,
        }
    # Register-indexed: [rB, rI] or [rB, rI, lsl #s]
    m = re.match(
        r"^\[\s*([a-z0-9]+)\s*,\s*([a-z0-9]+)(?:\s*,\s*lsl\s*#(\d+))?\s*\]$",
        s,
        re.IGNORECASE,
    )
    if m:
        return {
            "kind": "reg",
            "base": norm_reg(m.group(1)),
            "index": norm_reg(m.group(2)),
            "shift": int(m.group(3)) if m.group(3) is not None else 0,
        }
    return None


def parse_target_load(line: str) -> dict | None:
    """Return parsed load descriptor if `line` is a non-stack, non-PC load to guard."""
    code = COMMENT_RE.sub("", line).strip()
    if not code:
        return None

    m = SINGLE_LDR_RE.match(code)
    if m:
        op, cond, rt_s, addr_s = m.group(1).lower(), m.group(2), m.group(3), m.group(4)
        rt = norm_reg(rt_s)
        addr = parse_addr_expr(addr_s)
        if not addr:
            raise RuntimeError(f"Unrecognized load address in XIP code: {code}")
        if addr["base"] == "r13":
            return None
        if addr["base"] == "r15" or rt in ("r13", "r15"):
            raise RuntimeError(f"Unsupported PC/SP load in XIP code: {code}")
        return {
            "type": "single",
            "op": op,
            "cond": cond.lower() if cond else None,
            "rt": rt,
            "addr": addr,
            "raw": line,
        }

    m = LDRD_RE.match(code)
    if m:
        cond, rt1_s, rt2_s, addr_s = m.group(1), m.group(2), m.group(3), m.group(4)
        rt1 = norm_reg(rt1_s)
        rt2 = norm_reg(rt2_s) if rt2_s else f"r{reg_num(rt1) + 1}"
        addr = parse_addr_expr(addr_s)
        if not addr:
            raise RuntimeError(f"Unrecognized ldrd address in XIP code: {code}")
        if addr["base"] == "r13":
            return None
        if addr["base"] == "r15" or rt1 in ("r13", "r15") or rt2 in ("r13", "r15"):
            raise RuntimeError(f"Unsupported PC/SP ldrd in XIP code: {code}")
        return {
            "type": "ldrd",
            "op": "ldrd",
            "cond": cond.lower() if cond else None,
            "rt1": rt1,
            "rt2": rt2,
            "addr": addr,
            "raw": line,
        }

    m = LDM_RE.match(code)
    if m:
        op, cond, rb_s, wb, reglist_s = m.group(1).lower(), m.group(2), m.group(3), m.group(4), m.group(5)
        rb = norm_reg(rb_s)
        if rb == "r13":
            return None
        regs = expand_reg_list(reglist_s)
        if rb == "r15" or not regs or "r15" in regs or "r13" in regs:
            raise RuntimeError(f"Unsupported PC/SP ldm in XIP code: {code}")
        is_db = op in ("ldmdb", "ldmea")
        return {
            "type": "ldm",
            "op": op,
            "cond": cond.lower() if cond else None,
            "base": rb,
            "wb": bool(wb),
            "db": is_db,
            "regs": regs,
            "reglist": reglist_s,
            "raw": line,
        }

    m = VLDR_RE.match(code)
    if m:
        cond, vreg, addr_s = m.group(1), m.group(2).lower(), m.group(3)
        addr = parse_addr_expr(addr_s)
        if not addr:
            raise RuntimeError(f"Unrecognized vldr address in XIP code: {code}")
        if addr["base"] == "r13":
            return None
        if addr["base"] == "r15":
            raise RuntimeError(f"Unsupported PC-relative vldr in XIP code: {code}")
        return {
            "type": "vldr",
            "op": "vldr",
            "cond": cond.lower() if cond else None,
            "vreg": vreg,
            "is_double": vreg.startswith("d"),
            "addr": addr,
            "raw": line,
        }

    m = VLDM_RE.match(code)
    if m:
        op, cond, rb_s, wb, reglist_s = m.group(1).lower(), m.group(2), m.group(3), m.group(4), m.group(5)
        rb = norm_reg(rb_s)
        if rb == "r13":
            return None
        if rb == "r15":
            raise RuntimeError(f"Unsupported PC-relative vldm in XIP code: {code}")
        words = vfp_reg_list_words(reglist_s)
        if words <= 0:
            raise RuntimeError(f"Empty VFP register list in XIP code: {code}")
        return {
            "type": "vldm",
            "op": op,
            "cond": cond.lower() if cond else None,
            "base": rb,
            "wb": bool(wb),
            "db": op == "vldmdb",
            "words": words,
            "reglist": reglist_s,
            "raw": line,
        }

    if LOAD_MNEM_RE.match(code):
        raise RuntimeError(f"Unrecognized load instruction in XIP code: {code}")

    return None


def is_apsr_dead(lines: list[str], start_idx: int, check_geq: bool = False) -> bool:
    """Conservatively check whether APSR flags are dead at `start_idx`."""
    nzcv_killed = False
    for j in range(start_idx, min(len(lines), start_idx + 24)):
        line = lines[j]
        if is_skip_line(line):
            continue
        code = COMMENT_RE.sub("", line).strip()
        if not code:
            continue
        if LABEL_RE.match(code) or code.startswith("."):
            return False
        if RETURN_RE.match(code) or KILL_ALL_APSR_RE.match(code):
            return True
        if READ_GEQ_RE.match(code):
            return False
        if not nzcv_killed:
            if READ_APSR_RE.match(code) or RRX_SHIFTER_RE.search(code):
                return False
            if KILL_NZCV_RE.match(code):
                if not check_geq:
                    return True
                nzcv_killed = True
                continue
        if CONTROL_FLOW_RE.match(code):
            return False
    return False


def emit_add_sub_imm(dst: str, src: str, imm: int) -> str:
    d, s = asm_reg(dst), asm_reg(src)
    if imm == 0:
        return f"\tmov\t{d}, {s}\n" if d != s else ""
    if imm > 0:
        return f"\taddw\t{d}, {s}, #{imm}\n"
    return f"\tsubw\t{d}, {s}, #{-imm}\n"


def emit_store_reg(val_reg: str, target_reg: str, saved_slots: dict[str, int]) -> str:
    if target_reg in saved_slots:
        return f"\tstr\t{asm_reg(val_reg)}, [sp, #{saved_slots[target_reg]}]\n"
    if val_reg == target_reg:
        return ""
    return f"\tmov\t{asm_reg(target_reg)}, {asm_reg(val_reg)}\n"


def emit_ea_and_wb(addr: dict, saved_slots: dict[str, int]) -> list[str]:
    """Emit effective address into r0 and perform any pre/post writeback of base."""
    out: list[str] = []
    kind = addr["kind"]
    rb = addr["base"]
    if kind == "imm":
        s = emit_add_sub_imm("r0", rb, addr["imm"])
        if s:
            out.append(s)
    elif kind == "pre_imm":
        s = emit_add_sub_imm("r0", rb, addr["imm"])
        if s:
            out.append(s)
        wb_s = emit_store_reg("r0", rb, saved_slots)
        if wb_s:
            out.append(wb_s)
    elif kind == "post_imm":
        if rb != "r0":
            out.append(f"\tmov\tr0, {asm_reg(rb)}\n")
        imm = addr["imm"]
        if imm != 0:
            if rb in saved_slots:
                out.append(emit_add_sub_imm("r12", rb, imm))
                out.append(f"\tstr\tip, [sp, #{saved_slots[rb]}]\n")
            else:
                out.append(emit_add_sub_imm(rb, rb, imm))
    elif kind == "reg":
        ri = addr["index"]
        sh = addr["shift"]
        if sh:
            out.append(f"\tadd.w\tr0, {asm_reg(rb)}, {asm_reg(ri)}, lsl #{sh}\n")
        else:
            out.append(f"\tadd.w\tr0, {asm_reg(rb)}, {asm_reg(ri)}\n")
    return out


def emit_guarded_load(info: dict, seq: int, preserve_apsr: bool, uncond_raw: str) -> list[str]:
    """Emit fast-path + internal-flash slow-path wrapper for a parsed load."""
    out: list[str] = []
    lbl_fast = f".Lxip_f_{seq}"
    lbl_slow = f".Lxip_s_{seq}"
    lbl_done = f".Lxip_d_{seq}"

    # Determine all registers used or written by the load so APSR scratch never collides.
    used: set[str] = set()
    ltype = info["type"]
    if ltype == "single":
        used.add(info["rt"])
        used.add(info["addr"]["base"])
        if info["addr"]["kind"] == "reg":
            used.add(info["addr"]["index"])
    elif ltype == "ldrd":
        used.update([info["rt1"], info["rt2"], info["addr"]["base"]])
    elif ltype == "ldm":
        used.add(info["base"])
        used.update(info["regs"])
    elif ltype == "vldr":
        used.add(info["addr"]["base"])
    elif ltype == "vldm":
        used.add(info["base"])

    apsr_reg = None
    if preserve_apsr:
        for cand in SCRATCH_CANDIDATES:
            if cand not in used:
                apsr_reg = cand
                break
        if apsr_reg is None:
            raise RuntimeError(f"No scratch register available for APSR save on: {uncond_raw.strip()}")
        out.append(f"\tpush\t{{{asm_reg(apsr_reg)}}}\n")
        out.append(f"\tmrs\t{asm_reg(apsr_reg)}, apsr\n")

    # Fast-path test: QSPI XIP (0x12000000..0x13ffffff) and QEMU extflash (0x10000000+) have bit 28 set.
    if ltype in ("single", "ldrd", "vldr") and info["addr"]["kind"] == "reg" and info["addr"]["shift"] == 0:
        rb, ri = info["addr"]["base"], info["addr"]["index"]
        out.append(f"\ttst.w\t{asm_reg(rb)}, #0x10000000\n")
        out.append(f"\tbne.n\t{lbl_slow}\n")
        out.append(f"\ttst.w\t{asm_reg(ri)}, #0x10000000\n")
        out.append(f"\tbeq.n\t{lbl_fast}\n")
        out.append(f"{lbl_slow}:\n")
    else:
        rb = info["base"] if ltype in ("ldm", "vldm") else info["addr"]["base"]
        out.append(f"\ttst.w\t{asm_reg(rb)}, #0x10000000\n")
        out.append(f"\tbeq.n\t{lbl_fast}\n")

    # Slow path: execute load inside internal flash via pure-code veneer.
    if ltype == "single":
        saved = {"r0": 0, "r12": 4, "r14": 8}
        out.append("\tpush\t{r0, ip, lr}\n")
        out.extend(emit_ea_and_wb(info["addr"], saved))
        out.append(f"\tbl\t__xip_v_{info['op']}\n")
        st = emit_store_reg("r0", info["rt"], saved)
        if st:
            out.append(st)
        out.append("\tpop\t{r0, ip, lr}\n")
    elif ltype == "ldrd":
        saved = {"r0": 0, "r1": 4, "r12": 8, "r14": 12}
        out.append("\tpush\t{r0, r1, ip, lr}\n")
        out.extend(emit_ea_and_wb(info["addr"], saved))
        out.append("\tbl\t__xip_v_ldrd\n")
        st1 = emit_store_reg("r0", info["rt1"], saved)
        if st1:
            out.append(st1)
        st2 = emit_store_reg("r1", info["rt2"], saved)
        if st2:
            out.append(st2)
        out.append("\tpop\t{r0, r1, ip, lr}\n")
    elif ltype == "ldm":
        count = len(info["regs"])
        byte_sz = 4 * count
        rb = info["base"]
        saved = {"r0": 0, "r1": 4, "r2": 8, "r12": 12, "r14": 16}
        out.append(f"\tsub\tsp, sp, #{byte_sz}\n")
        out.append("\tpush\t{r0, r1, r2, ip, lr}\n")
        if info["db"]:
            out.append(emit_add_sub_imm("r0", rb, -byte_sz))
            if info["wb"] and rb not in info["regs"]:
                wb_s = emit_store_reg("r0", rb, saved)
                if wb_s:
                    out.append(wb_s)
        else:
            if rb != "r0":
                out.append(f"\tmov\tr0, {asm_reg(rb)}\n")
            if info["wb"] and rb not in info["regs"]:
                out.append(emit_add_sub_imm("r12", "r0", byte_sz))
                wb_s = emit_store_reg("r12", rb, saved)
                if wb_s:
                    out.append(wb_s)
        out.append("\tadd\tr1, sp, #20\n")
        out.append(f"\tmovw\tr2, #{count}\n")
        out.append("\tbl\t__xip_v_ldm\n")
        out.append("\tpop\t{r0, r1, r2, ip, lr}\n")
        if count == 1:
            out.append(f"\tldr\t{asm_reg(info['regs'][0])}, [sp], #4\n")
        else:
            out.append(f"\tldmia.w\tsp!, {info['reglist']}\n")
    elif ltype == "vldr":
        if info["is_double"]:
            saved = {"r0": 0, "r1": 4, "r12": 8, "r14": 12}
            out.append("\tpush\t{r0, r1, ip, lr}\n")
            out.extend(emit_ea_and_wb(info["addr"], saved))
            out.append("\tbl\t__xip_v_ldrd\n")
            out.append(f"\tvmov\t{info['vreg']}, r0, r1\n")
            out.append("\tpop\t{r0, r1, ip, lr}\n")
        else:
            saved = {"r0": 0, "r12": 4, "r14": 8}
            out.append("\tpush\t{r0, ip, lr}\n")
            out.extend(emit_ea_and_wb(info["addr"], saved))
            out.append("\tbl\t__xip_v_ldr\n")
            out.append(f"\tvmov\t{info['vreg']}, r0\n")
            out.append("\tpop\t{r0, ip, lr}\n")
    elif ltype == "vldm":
        words = info["words"]
        byte_sz = 4 * words
        rb = info["base"]
        saved = {"r0": 0, "r1": 4, "r2": 8, "r12": 12, "r14": 16}
        out.append(f"\tsub\tsp, sp, #{byte_sz}\n")
        out.append("\tpush\t{r0, r1, r2, ip, lr}\n")
        if info["db"]:
            out.append(emit_add_sub_imm("r0", rb, -byte_sz))
            if info["wb"]:
                wb_s = emit_store_reg("r0", rb, saved)
                if wb_s:
                    out.append(wb_s)
        else:
            if rb != "r0":
                out.append(f"\tmov\tr0, {asm_reg(rb)}\n")
            if info["wb"]:
                out.append(emit_add_sub_imm("r12", "r0", byte_sz))
                wb_s = emit_store_reg("r12", rb, saved)
                if wb_s:
                    out.append(wb_s)
        out.append("\tadd\tr1, sp, #20\n")
        out.append(f"\tmovw\tr2, #{words}\n")
        out.append("\tbl\t__xip_v_ldm\n")
        out.append("\tpop\t{r0, r1, r2, ip, lr}\n")
        out.append(f"\tvldmia\tsp!, {info['reglist']}\n")

    out.append(f"\tb.n\t{lbl_done}\n")
    out.append(f"{lbl_fast}:\n")
    out.append(uncond_raw if uncond_raw.endswith("\n") else uncond_raw + "\n")
    out.append(f"{lbl_done}:\n")

    if apsr_reg is not None:
        out.append(f"\tmsr\tapsr_nzcvqg, {asm_reg(apsr_reg)}\n")
        out.append(f"\tpop\t{{{asm_reg(apsr_reg)}}}\n")

    return out


def emit_it_run(cond: str, run: list[tuple[bool, list[str], str]]) -> list[str]:
    """Re-emit a contiguous run of non-load IT instructions with a minimal IT prefix."""
    if not run:
        return []
    first_is_t = run[0][0]
    base_cond = cond if first_is_t else INV_COND[cond]
    mask = "".join("t" if (is_t == first_is_t) else "e" for is_t, _, _ in run[1:])
    res: list[str] = []
    # Preserve leading directives from the first instruction before the IT opcode.
    res.extend(run[0][1])
    res.append(f"\tit{mask}\t{base_cond}\n")
    res.append(run[0][2])
    for _, dirs, insn in run[1:]:
        res.extend(dirs)
        res.append(insn)
    return res


def update_section_state(code: str, in_text: bool) -> bool:
    low = code.lower()
    if low == ".text" or low.startswith(".text "):
        return True
    if low in (".data", ".bss", ".rodata") or low.startswith((".data ", ".bss ", ".rodata ")):
        return False
    if low.startswith(".section"):
        m = re.match(r'\.section\s+([^,\s]+)(?:\s*,\s*"([^"]*)")?', code, re.IGNORECASE)
        if m:
            sec_name = m.group(1).lower()
            # Keep internal-flash unprivileged dispatcher unpatched (see xip-sections.ld).
            if sec_name == ".text.prv_invoke_unprivileged":
                return False
            flags = (m.group(2) or "").lower()
            if flags.startswith("0x"):
                try:
                    return bool(int(flags, 16) & 0x4)  # SHF_EXECINSTR
                except ValueError:
                    return False
            if "x" in flags:
                return True
            return bool(sec_name.startswith(".text") and not flags)
    return in_text


def transform_asm(text: str) -> tuple[str, int]:
    """Transform ARM Thumb-2 assembly so every non-stack load routes XIP addresses via internal flash."""
    lines = text.splitlines(keepends=True)
    has_geq = any(READ_GEQ_RE.match(COMMENT_RE.sub("", ln).strip()) for ln in lines)
    out: list[str] = []
    rewritten = 0
    seq = 0
    in_text = True
    i = 0
    n = len(lines)

    while i < n:
        line = lines[i]
        code = COMMENT_RE.sub("", line).strip()
        if code.startswith("."):
            in_text = update_section_state(code, in_text)
            out.append(line)
            i += 1
            continue

        if not in_text or is_skip_line(line) or LABEL_RE.match(code):
            out.append(line)
            i += 1
            continue

        it_m = IT_RE.match(code)
        if it_m:
            it_mnem = it_m.group(1).lower()
            cond = it_m.group(2).lower()
            slots = [True] + [c == "t" for c in it_mnem[2:]]
            # Collect body instructions + any interleaved debug/cfi directives.
            items: list[tuple[bool, list[str], str]] = []
            j = i + 1
            pending_dirs: list[str] = []
            while j < n and len(items) < len(slots):
                jcode = COMMENT_RE.sub("", lines[j]).strip()
                if is_skip_line(lines[j]) or not jcode or LABEL_RE.match(jcode) or jcode.startswith("."):
                    pending_dirs.append(lines[j])
                    j += 1
                    continue
                items.append((slots[len(items)], pending_dirs, lines[j]))
                pending_dirs = []
                j += 1

            # Check if any instruction in this IT block is a target load.
            parsed_items = [parse_target_load(insn) for _, _, insn in items]
            if not any(parsed_items):
                out.append(line)
                for _, dirs, insn in items:
                    out.extend(dirs)
                    out.append(insn)
                i = j
                continue

            after_apsr_live = not is_apsr_dead(lines, j, check_geq=has_geq)
            run: list[tuple[bool, list[str], str]] = []
            for idx_item, ((is_t, dirs, insn), pinfo) in enumerate(zip(items, parsed_items)):
                if pinfo is None:
                    run.append((is_t, dirs, insn))
                else:
                    if run:
                        out.extend(emit_it_run(cond, run))
                        run = []
                    out.extend(dirs)
                    eff_cond = cond if is_t else INV_COND[cond]
                    inv_eff = INV_COND[eff_cond]
                    lbl_skip = f".Lxip_sk_{seq}"
                    uncond = strip_cond_from_insn(insn, eff_cond)
                    has_more_it = idx_item + 1 < len(items)
                    out.append(f"\tb{inv_eff}\t{lbl_skip}\n")
                    out.extend(
                        emit_guarded_load(
                            pinfo,
                            seq,
                            preserve_apsr=(has_more_it or after_apsr_live),
                            uncond_raw=uncond,
                        )
                    )
                    out.append(f"{lbl_skip}:\n")
                    seq += 1
                    rewritten += 1
            if run:
                out.extend(emit_it_run(cond, run))
            i = j
            continue

        pinfo = parse_target_load(line)
        if pinfo is not None:
            preserve_apsr = not is_apsr_dead(lines, i + 1, check_geq=has_geq)
            out.extend(emit_guarded_load(pinfo, seq, preserve_apsr=preserve_apsr, uncond_raw=line))
            seq += 1
            rewritten += 1
            i += 1
            continue

        out.append(line)
        i += 1

    return "".join(out), rewritten


def widen_branches(text: str, line_numbers: set[int], seq_start: int = 0) -> tuple[str, bool]:
    """Widen out-of-range cbz/cbnz or explicit `.n` branches without clobbering APSR."""
    plines = text.splitlines(keepends=True)
    changed = False
    seq = seq_start
    for lno in sorted(line_numbers):
        if 1 <= lno <= len(plines):
            code = COMMENT_RE.sub("", plines[lno - 1])
            cm = CBZ_RE.match(code)
            if cm:
                inv = "cbnz" if cm.group(1).lower() == "cbz" else "cbz"
                lbl = f".Le216_cbz_{seq}"
                seq += 1
                plines[lno - 1] = f"\t{inv}\t{cm.group(2)}, {lbl}\n\tb.w\t{cm.group(3)}\n{lbl}:\n"
                changed = True
                continue
            bm = SHORT_B_RE.match(code)
            if bm:
                plines[lno - 1] = f"\t{bm.group(1)}.w\t{bm.group(2)}\n"
                changed = True
    return "".join(plines), changed


# Backwards-compatible alias used by unit tests.
widen_cbz_lines = widen_branches


def main(argv: list[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    if len(args) >= 2 and args[0] == "--as":
        real_as = args[1]
        args = args[2:]
    else:
        real_as = os.environ.get("ERRATA216_REAL_AS", "arm-pebbleos-eabi-as")

    in_idx = None
    skip_next = False
    for idx, a in enumerate(args):
        if skip_next:
            skip_next = False
            continue
        if a in ("-o", "-I", "-defsym", "-march", "-mcpu", "-mfpu", "-mfloat-abi", "-meabi"):
            skip_next = True
            continue
        if not a.startswith("-") and os.path.isfile(a):
            in_idx = idx

    from_stdin = False
    if in_idx is None:
        if any(a in ("--version", "-v", "--help") for a in args) or sys.stdin.isatty():
            return subprocess.call([real_as] + args)
        src = sys.stdin.buffer.read().decode("utf-8", errors="surrogateescape")
        from_stdin = True
    else:
        with open(args[in_idx], encoding="utf-8", errors="surrogateescape") as f:
            src = f.read()

    patched, count = transform_asm(src)
    if count == 0 and not from_stdin:
        return subprocess.call([real_as] + args)

    fd, tmp_path = tempfile.mkstemp(suffix=".s", prefix="e216_")
    try:
        with os.fdopen(fd, "w", encoding="utf-8", errors="surrogateescape") as f:
            f.write(patched)
        new_args = list(args)
        if from_stdin:
            new_args.append(tmp_path)
        else:
            new_args[in_idx] = tmp_path

        cur_asm = patched
        seq = 0
        res = subprocess.run([real_as] + new_args, check=False, capture_output=True, text=True)
        for _ in range(16):
            if res.returncode == 0 or "branch out of range" not in res.stderr:
                break
            bad_lines = {int(m.group(1)) for m in BRANCH_OOR_RE.finditer(res.stderr)}
            widened, changed = widen_branches(cur_asm, bad_lines, seq_start=seq)
            if not changed:
                break
            seq += len(bad_lines)
            cur_asm = widened
            with open(tmp_path, "w", encoding="utf-8", errors="surrogateescape") as f:
                f.write(cur_asm)
            res = subprocess.run([real_as] + new_args, check=False, capture_output=True, text=True)

        if res.stdout:
            sys.stdout.write(res.stdout)
        if res.stderr:
            sys.stderr.write(res.stderr)
        return res.returncode
    finally:
        try:
            os.unlink(tmp_path)
        except OSError:
            pass


if __name__ == "__main__":
    sys.exit(main())
