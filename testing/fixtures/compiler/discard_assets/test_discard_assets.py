#!/usr/bin/env python3
"""What `wlalink -d` keeps of the SEMISUPERFREE asset banks (2026-11-30):
an asset and a C const that nothing names are not in the ROM, a referenced
one and an ASSET_SECTION_KEEP one are, and the link names the dropped asset
in its output. Before the wla-dx fix every SEMISUPERFREE section was kept,
so `unused_blob` and `unused_table` were in the ROM and this test failed.
Assumes `make` produced discard_assets.sfc; it links once more to read the
output of the link."""
from __future__ import annotations
import subprocess
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna, assert_mem  # noqa: E402
ROM = HERE / "discard_assets.sfc"
SYM = HERE / "discard_assets.sym"


def sym_blocks() -> tuple[set[str], dict[str, str]]:
    """The section names and the labels (name -> bank:address) of the .sym."""
    sections, labels, mode = set(), {}, None
    for line in SYM.read_text(errors="replace").splitlines():
        if line.startswith("["):
            mode = line.strip()
            continue
        f = line.split()
        if mode == "[sections]" and len(f) >= 5:
            sections.add(" ".join(f[4:]))
        elif mode == "[labels]" and len(f) >= 2:
            labels[f[1]] = f[0]
    return sections, labels


def run() -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first)")
    fails = 0

    def check(ok: bool, what: str) -> None:
        nonlocal fails
        print(("PASS " if ok else "FAIL ") + what)
        fails += not ok

    sections, labels = sym_blocks()
    check("asset.used_blob" in sections, "the asset main.c reads is linked")
    check("asset.kept_blob" in sections, "the ASSET_SECTION_KEEP asset is linked, though nothing names it")
    check("asset.unused_blob" not in sections, "the asset nothing names is not linked")
    check("used_table" in labels, "the C const main.c reads is linked")
    check("unused_table" not in labels, "the C const nothing reads is not linked")
    check("asset.sized_blob" in sections, "the asset named only through _sizeof_sized_blob is linked")
    check("asset.bank_blob" in sections, "the asset named only through its bank byte :bank_blob is linked")
    bank = int(labels.get("bank_blob", "00:0").split(":")[0], 16)

    # The link's own line: relink (the ROM removed, make links again) and read it.
    ROM.unlink()
    out = subprocess.run(["make", "-s"], cwd=HERE, capture_output=True, text=True)
    line = [l for l in out.stdout.splitlines() if l.startswith("[LD] assets nothing refers to")]
    check(out.returncode == 0 and ROM.is_file(), "the relink succeeds")
    check(len(line) == 1 and "unused_blob (4096 bytes)" in line[0], "the link names the dropped asset and its size")
    check(len(line) == 1 and "used_blob (" not in line[0].replace("unused_blob (", "") and "kept_blob" not in line[0],
          "the link names no asset it kept")
    if line:
        print("     " + line[0])

    luna = find_luna()
    for name, want in [("r_sum", "6AC54162"), ("done", "EFBE"), ("kept_blob", "C33C7788"),
                       ("r_sizes", f"0600{bank:02X}00")]:
        ok, detail = assert_mem(luna, ROM, 1_000_000, [(name, want)])
        check(ok, f"{name} = {want}" + ("" if ok else f": {detail}"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
