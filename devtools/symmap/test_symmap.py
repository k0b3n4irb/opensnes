#!/usr/bin/env python3
"""Regression test for symmap.py's WRAM-overlap detector.

`symmap.py --check-overlap` is the static analysis that catches bank $00 ↔ bank
$7E WRAM-mirror collisions (a silent-corruption class). This test pins its two
verdicts against committed `.sym` fixtures so the detector can't silently rot:

  - fixtures/broken/wram_overlap.sym — intentional collision → must FAIL (rc 1)
  - fixtures/clean/hello_world.sym   — known-good           → must PASS (rc 0)

These fixtures were re-homed from the removed `tools/debug-fixtures/` (which the
old opensnes-emu test runner consumed); this test is their live consumer now.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SYMMAP = HERE / "symmap.py"
FIXTURES = HERE / "fixtures"


def _check(sym: Path, flag: str = "--check-overlap") -> int:
    return subprocess.run(
        [sys.executable, str(SYMMAP), flag, "--no-color", str(sym)],
        capture_output=True, text=True,
    ).returncode


def main() -> int:
    cases = [
        ("broken/wram_overlap.sym", "--check-overlap", 1,
         "overlap must be detected"),
        ("clean/hello_world.sym", "--check-overlap", 0,
         "clean map must pass"),
        # RAM band budget (defect B2): a bank-$00 RAMSECTION crossing or
        # placed past $2000 is silently wrong-banked by C code — must fail.
        ("broken/ram_band_overflow.sym", "--check-ram-budget", 1,
         "RAM past $2000 must be detected"),
        ("clean/hello_world.sym", "--check-ram-budget", 0,
         "in-band RAM must pass"),
    ]
    failures = 0
    for rel, flag, want, desc in cases:
        sym = FIXTURES / rel
        if not sym.is_file():
            print(f"  FAIL  {rel}: fixture missing")
            failures += 1
            continue
        got = _check(sym, flag)
        if got == want:
            print(f"  PASS  {rel} [{flag}] (rc={got}) — {desc}")
        else:
            print(f"  FAIL  {rel} [{flag}]: rc={got}, expected {want} — {desc}")
            failures += 1

    # A LoROM image past 64 banks (FastROM): linker bank 64 prints as c0:,
    # which a fold blind to the mapping took for bank $00 (false "asset data
    # in bank $00", bank $00 free space read from another bank's labels).
    sys.path.insert(0, str(HERE))
    from symmap import SymbolTable
    big = ("[labels]\n80:8100 main\nc0:fff0 far_asset\nfe:8000 top_asset\n"
           "[sections]\n00000100 80:0100 8100 00000010 .text.main\n"
           "00200000 c0:0000 8000 00008000 asset.far\n")
    hirom = ("[labels]\nc0:8100 main\nc7:0000 table\n"
             "[sections]\n00008100 c0:8100 8100 00000010 .text.main\n"
             "00070000 c7:0000 0000 00000010 .rodata.1\n")
    with tempfile.TemporaryDirectory() as td:
        for name, text, want in (
                ("lorom", big, {"main": 0, "far_asset": 0x40, "top_asset": 0xFE}),
                ("hirom", hirom, {"main": 0, "table": 7})):
            path = Path(td) / f"{name}.sym"
            path.write_text(text)
            table = SymbolTable()
            table.parse(path)
            got = {k: table.symbols[k].bank for k in want}
            if name == "lorom":
                got_sec = [s.bank for s in table.sections]
                free = table.check_bank0_rom_overflow()[2]
                ok = got == want and got_sec == [0, 0x40] and free == 0x10000 - 0x8101
            else:
                ok = got == want and [s.bank for s in table.sections] == [0, 7]
            print(f"  {'PASS' if ok else 'FAIL'}  {name} banks {got}")
            failures += not ok

    if failures:
        print(f"\nsymmap regression: {failures} failure(s)")
        return 1
    print(f"\nsymmap regression: {len(cases) + 2}/{len(cases) + 2} ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
