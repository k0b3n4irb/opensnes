#!/usr/bin/env python3
"""How wlalink resolves "prefix.label" when no such label exists (2026-11-30).

Upstream's fallback (wla-dx issue #672) stripped the prefix of ANY dotted name
it could not find: `.dw typo.bar` linked to `bar` without a word. The fork
strips it only when the prefix is a namespace the link knows (a section of
that namespace, or a label named `prefix.something`), and `-d` resolves the
same way, so the section of a label reached through the fallback is kept.

1. The fixture ROM (built by `make`, so linked with -d): ns_part.asm, included
   ISOLATED in the namespace nsp, names the global ns_target as nsp.ns_target
   (a reference and a calculation); ns_target sits in an asset section nothing
   else names. Before the fix, -d dropped that section and wrote $0000.
2. The same objects linked again without -d: the same bytes.
3. Small sources linked with and without -d: the legitimate fallback (a
   namespace known by a label of its own, or by a section of that namespace)
   links, a typo is refused in both forms (reference and calculation) with
   the line that says why, and the case given up (an isolated include with no
   label of its own, wla-dx's namespace_test_6) is refused as documented in
   compiler/PINS.md.

Assumes `make` produced link_namespace.sfc."""
from __future__ import annotations
import shutil
import subprocess
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import TMP_ROOT, find_luna, assert_mem  # noqa: E402
ROM = HERE / "link_namespace.sfc"
SYM = HERE / "link_namespace.sym"
WLA = REPO / "bin" / "wla-65816"
WLALINK = REPO / "bin" / "wlalink"
WORK = TMP_ROOT / "link_namespace"

HDR = """.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $8000 $8000
.ENDME
.ROMBANKSIZE $8000
.ROMBANKS 1
.BANK 0 SLOT 0
.ORG 0
"""
# the global target, in a section only the reference under test keeps alive
TARGET = '.SECTION "target" FREE\nbar:  .db $AA\n.ENDS\n'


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


def link(name: str, files: dict[str, str], discard: bool) -> tuple[int, str, bytes]:
    """Assemble main.s of `files` and link it; (exit code, output, bytes at $8100)."""
    d = WORK / f"{name}{'_d' if discard else ''}"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    for fname, text in files.items():
        (d / fname).write_text(text)
    a = subprocess.run([str(WLA), "-o", "main.o", "main.s"], cwd=d, capture_output=True, text=True)
    if a.returncode != 0:
        return 99, a.stdout + a.stderr, b""
    (d / "linkfile").write_text("[objects]\nmain.o\n")
    cmd = [str(WLALINK)] + (["-d"] if discard else []) + ["linkfile", "out.sfc"]
    r = subprocess.run(cmd, cwd=d, capture_output=True, text=True)
    data = (d / "out.sfc").read_bytes()[0x100:0x106] if r.returncode == 0 else b""
    return r.returncode, r.stdout + r.stderr, data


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
    check("ns_target" in labels, "-d keeps ns_target, named only as nsp.ns_target from the namespaced include")
    rom = ROM.read_bytes()
    words_at = labels.get("nsp.ns_words")
    target = labels.get("ns_target", "00:0000")
    want = bytes([int(target[3:], 16) & 0xFF, int(target[3:], 16) >> 8, int(target[:2], 16)])
    got = rom[rom_offset(words_at):rom_offset(words_at) + 6] if words_at else b""
    check(got[:3] == want, f"the reference nsp.ns_target is ns_target ({want.hex()}, got {got[:3].hex()})")
    plus1 = (int(target[3:], 16) + 1) & 0xFFFF
    check("ns_target" in labels and got[4:6] == bytes([plus1 & 0xFF, plus1 >> 8]),
          "the calculation nsp.ns_target + 1 is ns_target + 1")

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
        w, t = nl.get("nsp.ns_words"), nl.get("ns_target", "00:0000")
        b = out.read_bytes()[rom_offset(w):rom_offset(w) + 3] if w else b""
        check(b == bytes([int(t[3:], 16) & 0xFF, int(t[3:], 16) >> 8, int(t[:2], 16)]),
              "without -d the reference is ns_target too")

    # 3. small sources
    own_label = {  # nsp is known: the include defines nsp.own
        "main.s": HDR + TARGET + '.INCLUDE "part.s" NAMESPACE "nsp" ISOLATED\n',
        "part.s": '.SECTION "words" FORCE ORG $100\nown:  .dw bar, bar + 1\n.ENDS\n',
    }
    by_section = {  # sns is known: a section of that namespace (its label is "keep", not "sns.keep")
        "main.s": HDR + TARGET + '.SECTION "named" FREE NAMESPACE "sns"\nkeep:  .db 0\n.ENDS\n'
                  '.INCLUDE "part.s" NAMESPACE "sns" ISOLATED\n',
        "part.s": '.SECTION "words" FORCE ORG $100\n  .dw bar, bar + 1\n.ENDS\n',
    }
    for name, files in [("own_label", own_label), ("by_section", by_section)]:
        for discard in (False, True):
            rc, text, data = link(name, files, discard)
            check(rc == 0 and data[:4] == bytes([0x00, 0x80, 0x01, 0x80]),
                  f"{name}{' -d' if discard else ''}: a known namespace falls back to bar, reference and calculation"
                  + ("" if rc == 0 else ": " + text.strip()))

    why = '"typo" is not a namespace of this link'
    cases = [
        ("typo_reference", '  .dw typo.bar\n', 'Reference to an unknown label "typo.bar"', True),
        ("typo_calculation", '  .dw typo.bar + 1\n', 'Unresolved reference to "typo.bar"', True),
        ("typo_no_suffix", '  .dw typo.nothing\n', 'unknown label "typo.nothing"', False),
    ]
    for name, line, message, says_why in cases:
        files = {"main.s": HDR + TARGET + '.SECTION "words" FORCE ORG $100\n' + line + '.ENDS\n'}
        for discard in (False, True):
            rc, text, _ = link(name, files, discard)
            check(rc not in (0, 99) and message in text and ((why in text) == says_why),
                  f"{name}{' -d' if discard else ''}: refused" + (", saying why" if says_why else "")
                  + ("" if rc not in (0, 99) else ": linked: " + text.strip()))

    # Given up on purpose (compiler/PINS.md): nothing tells the linker that "iso" is a namespace.
    given_up = {
        "main.s": HDR + TARGET + '.INCLUDE "part.s" NAMESPACE "iso" ISOLATED\n',
        "part.s": '.SECTION "words" FORCE ORG $100\n  .dw bar\n.ENDS\n',
    }
    rc, text, _ = link("given_up", given_up, False)
    check(rc not in (0, 99) and '"iso" is not a namespace of this link' in text,
          "an isolated include with no label of its own is refused (the documented limit)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
