#!/usr/bin/env python3
"""A 32-bit shift by 8..15 is a byte move (emit_kl_shift_byte, emit_kl_shl_byte).

Assumes `make` produced kl_byte_shift.sfc. Checks the emitted text (shr8 /
sar8 hold an `xba` and no `ror a`, shl8 / sshl8 an `xba` and no `rol a`), then on luna after the sweep that no
shift disagrees with the per-bit reference; rebuilt with
QBE_NO_KL_BYTE_SHIFT=1 the values stay right and the text check fails.
The ROM is rebuilt clean after (`--no-faults` skips that part).
"""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna  # noqa: E402

ROM = HERE / "kl_byte_shift.sfc"
ASM = HERE / "main.c.asm"
STEPS = 1_000_000_000
CASES = [("bad_shr", "0000"), ("bad_sar", "0000"), ("bad_chain", "0000"),
         ("bad_glob", "0000"), ("bad_shl", "0000"), ("bad_shl_more", "0000"),
         ("done", "EFBE")]


def body(text: str, fn: str) -> str:
    head = f"\n{fn}:\n"
    return text.split(head, 1)[1].split(".ENDS", 1)[0] if head in text else ""


def text_ok() -> bool:
    text = ASM.read_text() if ASM.is_file() else ""
    for fn, step in (("shr8", "ror a"), ("sar8", "ror a"), ("shl8", "rol a"), ("sshl8", "rol a")):
        b = body(text, fn)
        if not b or "\txba\n" not in b or step in b:
            return False
    return True


def values(luna: str) -> bool:
    cmd = [luna, "state", "-n", str(STEPS), "--out", os.devnull]
    for name, want in CASES:
        cmd += ["--assert", f"{name}={want}"]
    out = subprocess.run(cmd + [str(ROM)], capture_output=True, text=True,
                         timeout=1800, stdin=subprocess.DEVNULL).stdout
    lines = [l.strip() for l in out.splitlines() if l.strip().startswith(("PASS", "FAIL"))]
    print(out if len(lines) != len(CASES) else "\n".join(lines))
    return len(lines) == len(CASES) and all(l.startswith("PASS") for l in lines)


def build(env_extra: dict[str, str]) -> None:
    env = {k: v for k, v in os.environ.items() if "KL_BYTE_SHIFT" not in k}
    env.update(env_extra)
    for target in (["clean"], []):
        subprocess.run(["make", "-s", "-C", str(HERE)] + target, env=env, check=True,
                       stdout=subprocess.DEVNULL, stdin=subprocess.DEVNULL)


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first)")
    luna = find_luna()
    fails = 0
    ok = text_ok()
    print(("PASS " if ok else "FAIL ") + "shr8, sar8, shl8, sshl8: byte move, no per-bit ror / rol")
    fails += not ok
    ok = values(luna)
    print(("PASS " if ok else "FAIL ") + "every shift equals the per-bit reference")
    fails += not ok
    if "--no-faults" in sys.argv or fails:
        return 1 if fails else 0
    try:
        build({"QBE_NO_KL_BYTE_SHIFT": "1"})
        ok = values(luna)
        print(("PASS " if ok else "FAIL ") + "QBE_NO_KL_BYTE_SHIFT=1: values right")
        fails += not ok
        ok = not text_ok()
        print(("PASS " if ok else "FAIL ") + "QBE_NO_KL_BYTE_SHIFT=1: the byte move is gone")
        fails += not ok
    finally:
        build({})
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
