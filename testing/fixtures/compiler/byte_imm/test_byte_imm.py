#!/usr/bin/env python3
"""An immediate is as wide as the accumulator (emitload, w65816 emitter).

Assumes `make` produced byte_imm.sfc. Checks, in order:
  1. the emitted text: devtools/check_accu_width.py finds no immediate
     whose size disagrees with the accumulator in main.c.asm, and each
     s_* function stores the low byte of its address as `lda.b #<(...)`
     (s_ptr loads it before its `sep`, as `lda.w #`);
  2. on luna: out[] holds, after each constant byte, the low byte of the
     address the .sym file gives (tab, tab+3, the static, the function, the
     FAR object, tab+1 and st+2 in a row, tab+5 through a pointer), step
     reached 7 and done is $BEEF. Before the fix the second store ran the
     symbol's high byte as an opcode ($00, a BRK, for tab at $00:0067);
  3. the provoked fault: compiled with QBE_WIDTH_FAULT=1 (the old emission),
     the compiler stops with width_guard's internal error.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna  # noqa: E402

ROM = HERE / "byte_imm.sfc"
SYM = HERE / "byte_imm.sym"
ASM = HERE / "main.c.asm"
STEPS = 2_000_000


def sym_table() -> dict[str, int]:
    """name -> 16-bit address (the low byte is all a byte store keeps)."""
    tab = {}
    for line in SYM.read_text().splitlines():
        m = re.match(r"^([0-9a-f]{2}):([0-9a-f]{4}) (\S+)$", line)
        if m:
            tab[m.group(3)] = int(m.group(2), 16)
    return tab


def expected() -> str:
    s = sym_table()
    st = next(v for k, v in s.items() if k.startswith("st."))   # file-scope static
    lo = [4, s["tab"], 5, s["tab"] + 3, 6, st, 7, s["target_fn"], 8, s["ftab"],
          9, s["tab"] + 1, st + 2, 10, s["tab"] + 5, 0]
    return "".join(f"{v & 0xFF:02X}" for v in lo)


def body(text: str, fn: str) -> str:
    head = f"\n{fn}:\n"
    return text.split(head, 1)[1].split(".ENDS", 1)[0] if head in text else ""


def text_checks() -> list[tuple[str, bool]]:
    text = ASM.read_text() if ASM.is_file() else ""
    gate = subprocess.run([sys.executable, str(REPO / "devtools" / "check_accu_width.py"),
                           str(ASM)], capture_output=True, text=True)
    res = [("check_accu_width: no immediate sized against the accumulator",
            gate.returncode == 0)]
    if gate.returncode:
        print(gate.stdout, end="")
    for fn in ("s_sym", "s_off", "s_static", "s_fn", "s_far", "s_three"):
        res.append((f"{fn}: the address's low byte is an 8-bit immediate",
                    bool(re.search(r"\tlda\.b #<\(", body(text, fn)))))
    return res


def values(luna: str) -> list[tuple[str, bool]]:
    cases = [("out", expected()), ("step", "0700"), ("done", "EFBE")]
    cmd = [luna, "state", "-n", str(STEPS), "--out", os.devnull]
    for name, want in cases:
        cmd += ["--assert", f"{name}={want}"]
    out = subprocess.run(cmd + [str(ROM)], capture_output=True, text=True,
                         timeout=300, stdin=subprocess.DEVNULL).stdout
    lines = [l.strip() for l in out.splitlines()
             if l.strip().startswith(("PASS", "FAIL"))]
    if len(lines) != len(cases):
        sys.exit(f"luna gave {len(lines)} verdicts for {len(cases)} assertions:\n{out}")
    return [(f"{n} = {w}  ({l})", l.startswith("PASS")) for (n, w), l in zip(cases, lines)]


def guard_checks() -> list[tuple[str, bool]]:
    """The provoked fault: QBE_WIDTH_FAULT=1 brings the old `lda.w #` back,
    and the compiler's own check (width_guard) must stop the build."""
    src = REPO / "devtools" / "compiler-tests" / "cases" / "byte_imm.c"
    out = HERE / "fault.asm"
    try:
        r = subprocess.run([str(REPO / "bin" / "cc65816"), str(src), "-o", str(out)],
                           capture_output=True, text=True, stdin=subprocess.DEVNULL,
                           env=dict(os.environ, QBE_WIDTH_FAULT="1"))
    finally:
        out.unlink(missing_ok=True)
    return [("QBE_WIDTH_FAULT=1: the compiler refuses `lda.w #tab` under sep #$20",
             r.returncode != 0 and "width_guard" in r.stderr and "lda.w #tab" in r.stderr)]


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first)")
    fails = 0
    for what, ok in text_checks() + values(find_luna()) + guard_checks():
        print(("PASS " if ok else "FAIL ") + what)
        fails += not ok
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
