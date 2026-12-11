#!/usr/bin/env python3
"""Two bytes packed into a word in five instructions (mark_pack, w65816 emitter).

Assumes `make` produced pack.sfc. Checks, in order:
  1. the emitted text: pk_cast(), pk_mask(), pk_rev(), pk_same(), pk_s16()
     and pk_glob() pack with `xba` and an 8-bit load, no mask; pk_m7f()
     keeps its masks (a mask of 127 is not a pack);
  2. on luna, after the two sweeps of the 65 536 values of w: no mismatch
     against the word built by an add and a multiply, the branch on the
     pack's value right for zero and sign, the loop whose counter is either
     byte right, and each form's checksum equal to the one of a model of
     the C computed here;
  3. the provoked fault: rebuilt with QBE_PACK_FAULT=1 (`and a, 127` taken
     for `and a, 255`), pk_m7f()'s checksum must differ; and rebuilt with
     QBE_NO_PACK=1 every value must stay right and the text check must
     fail (the rule is what makes the 8-bit load). The ROM is rebuilt
     clean after (`--no-faults` skips this part).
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

ROM = HERE / "pack.sfc"
ASM = HERE / "main.c.asm"
STEPS = 150_000_000     # instructions; the sweeps end well before
M16 = 0xFFFF
TAKEN = ("pk_cast", "pk_mask", "pk_rev", "pk_same", "pk_s16", "pk_glob")


def le16(v: int) -> str:
    return (v & M16).to_bytes(2, "little").hex().upper()


def model() -> list[tuple[str, str]]:
    """The C of main.c on the host, at this target's widths (int 16 bits)."""
    keys = ("cast", "mask", "rev", "same", "s16", "glob", "m7f", "loop")
    h = dict.fromkeys(keys, 0)

    def mix(k: str, r: int) -> None:
        v = h[k]
        h[k] = ((((v << 5) | (v >> 11)) & M16 ^ r) + 0x9E37) & M16

    def one(a: int, b: int) -> None:
        pk = (a & 0xFF) | ((b << 8) & M16)
        for k in ("cast", "mask", "rev", "s16", "glob"):
            mix(k, pk)
        mix("same", (a & 0xFF) | ((a << 8) & M16))
        mix("m7f", (a & 0x7F) | ((b << 8) & M16))

    for w in range(0x10000):
        one(w, (w * 40503 + 0x1234) & M16)
        one(((w * 25033) & M16) ^ 0x5A5A, w)
    for w in range(0, 512, 37):
        for i in range(64):
            mix("loop", i | ((w << 8) & M16))
            mix("loop", (w & 0xFF) | (i << 8))
    cases = [(f"h_{k}", le16(v)) for k, v in h.items()]
    cases += [(f"bad_{k}", "0000") for k in keys + ("nz", "neg")]
    return cases + [("done", "EFBE")]


def body(text: str, fn: str) -> str:
    head = f"\n{fn}:\n"
    return text.split(head, 1)[1].split(".ENDS", 1)[0] if head in text else ""


def text_checks() -> list[tuple[str, bool]]:
    text = ASM.read_text() if ASM.is_file() else ""
    res = []
    for fn in TAKEN:
        b = body(text, fn)
        res.append((f"{fn}: xba and an 8-bit load, no mask",
                    "\txba\n\tsep #$20\n" in b and "and.w" not in b))
    b = body(text, "pk_m7f")
    res.append(("pk_m7f: not taken for a pack (its masks stay)",
                "and.w #$FF00" in b and "sep #$20" not in b))
    return res


def values(luna: str) -> dict[str, bool]:
    """One luna run for every assertion: luna prints one PASS / FAIL line
    per --assert, in order."""
    cases = model()
    cmd = [luna, "state", "-n", str(STEPS), "--out", os.devnull]
    for name, want in cases:
        cmd += ["--assert", f"{name}={want}"]
    out = subprocess.run(cmd + [str(ROM)], capture_output=True, text=True,
                         timeout=900, stdin=subprocess.DEVNULL).stdout
    lines = [l.strip() for l in out.splitlines()
             if l.strip().startswith(("PASS", "FAIL"))]
    if len(lines) != len(cases):
        sys.exit(f"luna gave {len(lines)} verdicts for {len(cases)} assertions:\n{out}")
    return {name: l.startswith("PASS") for (name, _), l in zip(cases, lines)}


def build(env_extra: dict[str, str]) -> None:
    env = {k: v for k, v in os.environ.items() if "QBE_" not in k or "PACK" not in k}
    env.update(env_extra)
    for target in (["clean"], []):
        subprocess.run(["make", "-s", "-C", str(HERE)] + target, env=env, check=True,
                       stdout=subprocess.DEVNULL, stdin=subprocess.DEVNULL)


def report(title: str, checks) -> int:
    fails = 0
    for what, ok in checks:
        print(("PASS " if ok else "FAIL ") + title + what)
        fails += not ok
    return fails


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first)")
    luna = find_luna()
    fails = report("", text_checks())
    fails += report("", values(luna).items())
    if "--no-faults" in sys.argv or fails:
        return 1 if fails else 0
    try:
        build({"QBE_PACK_FAULT": "1"})
        v = values(luna)
        ok = not v["h_m7f"] and not v["bad_m7f"]
        print(("PASS " if ok else "FAIL ")
              + "QBE_PACK_FAULT=1: pk_m7f must be wrong (a mask of 127 taken for 255)")
        fails += not ok
        build({"QBE_NO_PACK": "1"})
        v = values(luna)
        ok = all(v.values())
        print(("PASS " if ok else "FAIL ") + "QBE_NO_PACK=1: every value right")
        fails += not ok
        ok = not any(o for _, o in text_checks()[:len(TAKEN)])
        print(("PASS " if ok else "FAIL ") + "QBE_NO_PACK=1: the 8-bit loads are gone")
        fails += not ok
    finally:
        build({})
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
