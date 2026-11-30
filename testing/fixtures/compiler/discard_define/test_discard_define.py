#!/usr/bin/env python3
"""A .DEFINE written inside a section that `wlalink -d` drops (2026-11-30).

A definition is not part of its section's bytes: live code in another object
may use it while nothing names the section it is written in. Before the wla-dx
fix, discard.c counted the labels a calculation names only when the
calculation's own section was alive, so `-d` dropped the section of the label
the definition names too, and the live reference got the label's unplaced
address ($0000 + offset), with exit code 0 and no message. A definition now
keeps the sections of the labels it names wherever it is written, as one at
file scope always did.

1. The fixture ROM (built by `make`, so linked with -d): defs.asm defines
   DEF_ALIAS = def_target, DEF_PLUS1 = def_target + 1 and DEF_BANK =
   :def_target inside an asset section nothing names; data.asm (another
   object) uses the three. def_target must be in the ROM and main.c reads it
   back through the chain on luna (red before the fix: def_target dropped,
   the words $0000 / $0001, the bank $00).
2. The same objects linked again without -d: the same words.
3. Small sources linked with and without -d, each word checked against the
   address of `target` in the link's own .sym: a plain alias, a calculation,
   a chain of two definitions, the target in a third object, the
   definition at file scope (which was right before the fix too), and a
   calculation in a BANKHEADER section (before the fix, -d crashed on it:
   discard.c read the alive flag of the NULL that find_section() returns for
   such a section).

Assumes `make` produced discard_define.sfc."""
from __future__ import annotations
import shutil
import subprocess
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import TMP_ROOT, find_luna, assert_mem  # noqa: E402
ROM = HERE / "discard_define.sfc"
SYM = HERE / "discard_define.sym"
WLA = REPO / "bin" / "wla-65816"
WLALINK = REPO / "bin" / "wlalink"
WORK = TMP_ROOT / "discard_define"

HDR = """.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $8000 $8000
.ENDME
.ROMBANKSIZE $8000
.ROMBANKS 1
.BANK 0 SLOT 0
.ORG 0
"""
# the live user, in an object of its own: a FORCE section at offset 0
USER = HDR + '.SECTION "main" FORCE\n  .dw X\n.ENDS\n'
TARGET = '.SECTION "dead" FREE\ntarget:  .db 1\n.ENDS\n'


def sym_labels(path: Path) -> dict[str, str]:
    labels, mode = {}, None
    for line in path.read_text(errors="replace").splitlines():
        if line.startswith("["):
            mode = line.strip()
            continue
        f = line.split()
        if mode == "[labels]" and len(f) >= 2:
            labels[f[1]] = f[0]
    return labels


def rom_offset(addr: str) -> int:
    """LoROM bank:address of the .sym -> file offset."""
    bank, off = (int(x, 16) for x in addr.split(":"))
    return (bank & 0x7F) * 0x8000 + (off & 0x7FFF)


def link(name: str, files: dict[str, str], discard: bool) -> tuple[int, str, int, int | None]:
    """Assemble every .s of `files`, link them in order; (exit code, output,
    the word at offset 0, the address of `target` in the .sym or None)."""
    d = WORK / f"{name}{'_d' if discard else ''}"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    objs = []
    for fname, text in files.items():
        (d / fname).write_text(text)
        obj = fname[:-2] + ".o"
        a = subprocess.run([str(WLA), "-o", obj, fname], cwd=d, capture_output=True, text=True)
        if a.returncode != 0:
            return 99, a.stdout + a.stderr, -1, None
        objs.append(obj)
    (d / "linkfile").write_text("[objects]\n" + "\n".join(objs) + "\n")
    cmd = [str(WLALINK), "-S"] + (["-d"] if discard else []) + ["linkfile", "out.sfc"]
    r = subprocess.run(cmd, cwd=d, capture_output=True, text=True)
    if r.returncode != 0:
        return r.returncode, r.stdout + r.stderr, -1, None
    data = (d / "out.sfc").read_bytes()
    t = sym_labels(d / "out.sym").get("target")
    return 0, r.stdout + r.stderr, data[0] | (data[1] << 8), (int(t[3:], 16) if t else None)


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first)")
    fails = 0

    def check(ok: bool, what: str) -> None:
        nonlocal fails
        print(("PASS " if ok else "FAIL ") + what)
        fails += not ok

    # 1. the fixture, linked with -d by make
    labels = sym_labels(SYM)
    check("def_target" in labels, "-d keeps def_target, named only by definitions written in a dropped section")
    rom = ROM.read_bytes()
    words_at = labels.get("def_words")
    target = labels.get("def_target", "00:0000")
    t = int(target[3:], 16)
    got = rom[rom_offset(words_at):rom_offset(words_at) + 6] if words_at else b""
    want = bytes([t & 0xFF, t >> 8, int(target[:2], 16)])
    check(got[:3] == want, f"DEF_ALIAS and DEF_BANK are def_target ({want.hex()}, got {got[:3].hex()})")
    check("def_target" in labels and got[4:6] == bytes([(t + 1) & 0xFF, ((t + 1) >> 8) & 0xFF]),
          "DEF_PLUS1 is def_target + 1")

    luna = find_luna()
    for name, want_mem in [("r_bytes", "5AA5"), ("r_delta", "0100"), ("done", "EFBE")]:
        ok, detail = assert_mem(luna, ROM, 1_000_000, [(name, want_mem)])
        check(ok, f"{name} = {want_mem}" + ("" if ok else f": {detail}"))

    # 2. the same objects without -d
    WORK.mkdir(parents=True, exist_ok=True)
    out = WORK / "nodiscard.sfc"
    r = subprocess.run([str(WLALINK), "-S", "linkfile", str(out)], cwd=HERE, capture_output=True, text=True)
    check(r.returncode == 0, "the fixture links without -d" + ("" if r.returncode == 0 else ": " + r.stdout + r.stderr))
    if r.returncode == 0:
        nl = sym_labels(out.with_suffix(".sym"))
        w, tt = nl.get("def_words"), nl.get("def_target", "00:0000")
        b = out.read_bytes()[rom_offset(w):rom_offset(w) + 3] if w else b""
        check(b == bytes([int(tt[3:], 16) & 0xFF, int(tt[3:], 16) >> 8, int(tt[:2], 16)]),
              "without -d DEF_ALIAS and DEF_BANK are def_target too")

    # 3. small sources: (name, files, what X adds to target)
    holder = '.SECTION "deadA" FREE\n{defs}  nop\n.ENDS\n'
    cases = [
        ("alias", {"a.s": USER, "b.s": HDR + holder.format(defs=".DEFINE X target EXPORT\n") + TARGET}, 0),
        ("plus1", {"a.s": USER, "b.s": HDR + holder.format(defs=".DEFINE X target+1 EXPORT\n") + TARGET}, 1),
        ("chain", {"a.s": USER, "b.s": HDR + holder.format(defs=".DEF Y target+1\n.DEF X Y+1 EXPORT\n") + TARGET}, 2),
        ("third_object", {"a.s": USER, "b.s": HDR + holder.format(defs=".DEFINE X target+1 EXPORT\n"),
                          "c.s": HDR + TARGET}, 1),
        ("file_scope", {"a.s": USER, "b.s": HDR + ".DEFINE X target+1 EXPORT\n" + holder.format(defs="") + TARGET}, 1),
        # a calculation of a BANKHEADER section: -d read the alive flag of a NULL section (segfault)
        ("bank_header", {"a.s": HDR + '.SECTION "BANKHEADER"\n  .dw target+1\n.ENDS\n'
                                + '.SECTION "main" FORCE\n  .db 0\n.ENDS\n', "b.s": HDR + TARGET}, 1),
    ]
    for name, files, add in cases:
        for discard in (False, True):
            rc, text, word, taddr = link(name, files, discard)
            ok = rc == 0 and taddr is not None and word == ((taddr + add) & 0xFFFF)
            detail = f"exit code {rc} {text.strip()}" if rc != 0 else f"word ${word:04x}, target {'gone' if taddr is None else f'${taddr:04x}'}"
            check(ok, f"{name}{' -d' if discard else ''}: X is target + {add}, target linked" + ("" if ok else ": " + detail))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
