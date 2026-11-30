#!/usr/bin/env python3
"""Assets whose names start with a digit build, link and run (2026-12-01).

opensnes-sprite named `res/1hero.png`'s symbols `_1hero_*`, which the
compiler refuses (the assembler keeps such a label inside its section), and
the metasprite table `1hero_metasprite0`, which is not a C identifier. The
tools write `asset_1hero`. `walker.json` is the last stem in sorted order and
writes no _data.as: the assets_gen.asm rule of make/common.mk failed on that.

Assumes `make` produced digit_asset.sfc (red before the fix: no ROM)."""
from __future__ import annotations
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna, assert_mem  # noqa: E402
ROM = HERE / "digit_asset.sfc"


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first; before the fix it did not build)")
    fails = 0
    pal = (HERE / "res" / "1hero.pal").read_bytes()
    size = (HERE / "res" / "1hero.pic").stat().st_size
    specs = [("r_bytes", f"{size & 0xFF:02X}{size >> 8:02X}"), ("r_color", pal[2:4].hex().upper()),
             ("r_item", "0200"), ("r_clips", "0200"), ("done", "EFBE")]
    luna = find_luna()
    for name, want in specs:
        ok, detail = assert_mem(luna, ROM, 1_000_000, [(name, want)])
        print(("PASS " if ok else "FAIL ") + f"{name} = {want}" + ("" if ok else f": {detail}"))
        fails += not ok
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
