#!/usr/bin/env python3
"""crt0 gives the fixed colour a known value: COLDATA ($2132) is written $E0.

COLDATA's bits 7-5 choose the planes (blue, green, red) the write applies
to; a write of 0 selects none and leaves the fixed colour at its power-on
value, which fullsnes leaves unknown ("(?)", unchanged by reset). $E0
selects the three planes with intensity 0: black, what ppuReset() and
colorMathInit() write. luna powers the fixed colour to 0, so neither a
screenshot nor a manifest tells the two writes apart (`--poke 00:2132` does
not reach the PPU either): this check reads the write itself.

One ROM, traced from reset to main() (`luna state --until-pc main
--mem-trace F.csv --trace-writes 2132`): every write to $2132 before main()
must be $E0, and there must be at least one. crt0.asm is shared by every
memory map, so one ROM is enough.

Negative control (2026-12-08): on the tree before the fix (`stz $2132`) it
fails with "write 00 at $80:8545 (InitHardware+0xA6), expected E0"
(examples/text/print_string).

    python3 testing/boot_coldata.py [ROM]
"""
import csv
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from lib import REPO_ROOT, TMP_ROOT, find_luna  # noqa: E402

DEFAULT_ROM = REPO_ROOT / "examples" / "text" / "print_string" / "print_string.sfc"
EXPECTED = 0xE0


def hexval(field: str) -> int:
    """luna writes `$00:2132` for an address and `$E0` for a value."""
    return int(field.lstrip("$").split(":")[-1], 16)


def main() -> int:
    rom = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_ROM
    if not rom.is_file():
        print(f"boot_coldata: FAIL: {rom} not built")
        return 1
    TMP_ROOT.mkdir(parents=True, exist_ok=True)
    trace = TMP_ROOT / "boot_coldata.csv"
    trace.unlink(missing_ok=True)
    cmd = [find_luna(), "state", str(rom), "--until-pc", "main",
           "--mem-trace", str(trace), "--trace-writes", "2132", "--out", "-"]
    run = subprocess.run(cmd, capture_output=True, text=True)
    if run.returncode != 0 or not trace.is_file():
        print(f"boot_coldata: FAIL: luna exit {run.returncode}\n{run.stderr.strip()}")
        return 1
    with trace.open(newline="") as f:
        writes = [r for r in csv.DictReader(f)
                  if r["kind"] == "W" and hexval(r["addr"]) == 0x2132]
    bad = [r for r in writes if hexval(r["value"]) != EXPECTED]
    rel = rom.relative_to(REPO_ROOT) if rom.is_relative_to(REPO_ROOT) else rom
    if not writes:
        print(f"boot_coldata: FAIL: {rel}: no write to $2132 before main()")
        return 1
    if bad:
        for r in bad:
            print(f"boot_coldata: FAIL: {rel}: write {hexval(r['value']):02X} at "
                  f"{r['pc']} ({r['symbol']}), expected {EXPECTED:02X}")
        return 1
    trace.unlink(missing_ok=True)
    print(f"boot_coldata: OK: {rel}: {len(writes)} write(s) to $2132 before main(), "
          f"all {EXPECTED:02X} ({writes[0]['symbol']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
