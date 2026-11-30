#!/usr/bin/env python3
"""Sources whose names start with a digit build, link and run (2026-11-30).

The labels of a unit's string literals, compound literals, block-scope
statics, __func__ and file-scope statics carry its prefix. It was the bare
stem, and WLA-DX reads `1unit_string.1` as a number: the ROM did not
assemble. The driver writes `tu_<stem>` for such a stem. Checked: each of the
eight units returns its value on luna, and the .sym holds the prefixed labels.

Assumes `make` produced digit_stem.sfc (red before the fix: no ROM)."""
from __future__ import annotations
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna, assert_mem  # noqa: E402
ROM = HERE / "digit_stem.sfc"
SYM = HERE / "digit_stem.sym"
UNITS = ["1unit", "8bit", "12", "0x1", "1b", "0FFh", "1e5", "9"]


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first; before the fix it did not assemble)")
    fails = 0

    def check(ok: bool, what: str) -> None:
        nonlocal fails
        print(("PASS " if ok else "FAIL ") + what)
        fails += not ok

    labels = {l.split()[1] for l in SYM.read_text(errors="replace").splitlines()
              if len(l.split()) >= 2 and ":" in l.split()[0]}
    for unit in UNITS:
        check(f"k.tu_{unit}" in labels, f"the static k of {unit}.c is k.tu_{unit}")
        anon = [n for n in labels if n.startswith(f"tu_{unit}_")]
        check(len(anon) >= 3, f"{unit}.c's unnamed objects carry tu_{unit}_ ({len(anon)}: {sorted(anon)})")

    specs = []
    for i, unit in enumerate(UNITS):
        v = 0x1100 + 0x100 * i + 0xE0
        specs.append((f"r_{unit}", f"{v & 0xFF:02X}{v >> 8:02X}"))
    specs.append(("done", "EFBE"))
    luna = find_luna()
    for name, want in specs:
        ok, detail = assert_mem(luna, ROM, 1_000_000, [(name, want)])
        check(ok, f"{name} = {want}" + ("" if ok else f": {detail}"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
