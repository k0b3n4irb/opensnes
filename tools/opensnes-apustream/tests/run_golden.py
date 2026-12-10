#!/usr/bin/env python3
"""Golden tests of opensnes-apustream.

The tool has no ancestor to reproduce: its reference is what the receiver
does with an entry. Besides the byte-for-byte goldens of a small stream,
every pack here is decoded back the way the module and the receiver use it
(the entry table of _data.as, the parts of .aps, each entry's header record
in its own part) and replayed into a model of APU RAM, which must then hold
the input at --aram (or the input's last lap of the ring); no entry crosses
a 32 KB part, and no byte outside the destination is written.
"""
from __future__ import annotations

import re
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))
from golden import Golden  # noqa: E402

g = Golden("opensnes-apustream", __file__)
PART = 32768


def pattern(n: int, k: int = 29) -> bytes:
    return bytes((k * i + 0x5A + (i >> 8)) & 255 for i in range(n))


def replay(work: Path, stem: str, data: bytes, aram: int, ring: int, hdr_bytes: int) -> list[str]:
    """Decode the pack and run it into a model of APU RAM."""
    errs: list[str] = []
    aps = (work / f"{stem}.aps").read_bytes()
    text = (work / f"{stem}_data.as").read_text()
    parts = {m.group(1): i for i, m in enumerate(re.finditer(r'^(\w+_stream(?:_\d+)?):$', text, re.M))}
    if len(aps) > PART * len(parts) or len(aps) <= PART * (len(parts) - 1):
        errs.append(f".aps is {len(aps)} bytes for {len(parts)} part(s)")
    ent = re.findall(r"\.dw (\w+)\+(\d+), (\w+)\+(\d+)\n\s+\.db :(\w+), (\d+)", text)
    inc = (work / f"{stem}.inc").read_text()
    want_n = int(re.search(r"_ENTRIES\s+(\d+)", inc).group(1))
    if len(ent) != want_n:
        errs.append(f"{len(ent)} entries in _data.as, {want_n} in .inc")
    ram = bytearray(0x10000)
    written = bytearray(0x10000)
    for k, (hl, ho, dl, do, bl, rows) in enumerate(ent):
        ho, do, rows = int(ho), int(do), int(rows)
        if not (hl == dl == bl):
            errs.append(f"entry {k}: header, data and bank not in one part ({hl}, {dl}, {bl})")
            continue
        base = parts[hl] * PART
        if not 1 <= rows <= 63:
            errs.append(f"entry {k}: {rows} rows")
        if do + 3 * rows > PART or ho + hdr_bytes > PART:
            errs.append(f"entry {k}: crosses its part")
        rec = aps[base + ho:base + ho + hdr_bytes]
        dest, m2 = rec[0] | rec[1] << 8, rec[2]
        if m2 != 2 * rows:
            errs.append(f"entry {k}: record says 2m = {m2}, the entry {rows} rows")
        if hdr_bytes == 4 and rec[3] != 0:
            errs.append(f"entry {k}: pad byte {rec[3]}")
        src = aps[base + do:base + do + 3 * rows]
        # the receiver: row y, the pair to D+2y, the single to D+2m+y
        for y in range(rows):
            for a, v in ((dest + 2 * y, src[2 * y]), (dest + 2 * y + 1, src[2 * y + 1]),
                         (dest + 2 * rows + y, src[2 * rows + y])):
                ram[a] = v
                written[a] = 1
    span, want = len(data), data
    if ring:
        lap = bytearray(ring)
        for i, b in enumerate(data):
            lap[i % ring] = b                      # the last byte sent to each place wins
        want = bytes(lap[:min(ring, len(data))])
        span = min(ring, len(data))
    got = bytes(ram[aram:aram + span])
    if got != want:
        bad = next(i for i in range(span) if got[i] != want[i])
        errs.append(f"APU RAM differs from the input at ${aram + bad:04X}")
    outside = [a for a in range(0x10000) if written[a] and not aram <= a < aram + span]
    if outside:
        errs.append(f"{len(outside)} bytes written outside the destination (first ${outside[0]:04X})")
    return errs


def pack_case(label: str, data: bytes, args: list[str], aram: int = 0x1000, ring: int = 0, hdr: int = 4,
              outs: list[str] | None = None) -> None:
    def fn() -> list[str]:
        with tempfile.TemporaryDirectory() as td:
            work = Path(td)
            proc = g.run(["pack", "stream.bin", *args], work, write={"stream.bin": data})
            err = g.failure(proc)
            if err:
                return [err]
            errs = replay(work, "stream", data, aram, ring, hdr)
            if outs:
                errs += g.compare(work, outs)
            return errs
    g.check(label, "replayed into APU RAM" + (", goldens match" if outs else ""), fn)


OUTS = ["stream.aps", "stream.inc", "stream_data.as"]

# goldens: 1000 bytes (5 whole entries, the last one rewinds 2 bytes)
pack_case("pack 1000 bytes at $1000", pattern(1000), [], outs=OUTS)
pack_case("a whole number of entries", pattern(945), [])
pack_case("one row", pattern(3), [])
pack_case("4 bytes: the rewind is a whole entry", pattern(4), [])
pack_case("--header-bytes 3", pattern(1000), ["--header-bytes", "3"], hdr=3)
pack_case("--entry-bytes 9", pattern(500), ["--entry-bytes", "9"])
pack_case("--aram 0x2000", pattern(700), ["--aram", "0x2000"], aram=0x2000)
pack_case("--aram 8192 (decimal)", pattern(700), ["--aram", "8192"], aram=0x2000)
pack_case("three ROM parts", pattern(70000 // 3 * 3 + 1, 7)[:40000], ["--aram", "$0400"], aram=0x400)
pack_case("a ring of 4608 bytes, 5 laps", pattern(4608 * 5 - 999), ["--aram", "$3000", "--ring", "4608"],
          aram=0x3000, ring=4608)
pack_case("a ring of 300 bytes, not a multiple of 189", pattern(2400), ["--ring", "300"], ring=300)


def shared_records() -> list[str]:
    """Two laps of a ring share their header records: the records of a part
    are counted once per distinct destination and size."""
    with tempfile.TemporaryDirectory() as td:
        work = Path(td)
        proc = g.run(["inspect", "s.bin", "--ring", "1890", "--json"], work, write={"s.bin": pattern(1890 * 4)})
        if g.failure(proc):
            return [g.failure(proc)]
        import json
        s = json.loads(proc.stdout)["streams"][0]
        errs = []
        if s["entries"] != 40 or s["header_records"] != 10:
            errs.append(f"{s['entries']} entries, {s['header_records']} records (want 40, 10)")
        return errs


g.check("records shared between laps", "40 entries, 10 records", shared_records)

for label, args, data, needle in [
    ("--entry-bytes 100", ["--entry-bytes", "100"], pattern(600), "multiple of 3"),
    ("--entry-bytes 192", ["--entry-bytes", "192"], pattern(600), "from 3 to 189"),
    ("--header-bytes 2", ["--header-bytes", "2"], pattern(600), "3 or 4"),
    ("2 bytes", [], pattern(2), "at least one row"),
    ("--ring 100", ["--ring", "100"], pattern(600), "multiple of 3"),
    ("ring with 601 bytes", ["--ring", "300"], pattern(601), "multiple of 3"),
    ("past $FFFF", ["--aram", "$F000"], pattern(5000), "end of APU RAM"),
    ("--aram 12x", ["--aram", "12x"], pattern(600), "a number is expected"),
    ("over the receiver ($0280)", ["--aram", "$0280"], pattern(600), "stock receiver"),
    ("over the SPC700 registers ($00F0)", ["--aram", "$00F0"], pattern(30), "$00F0-$00FF"),
]:
    g.expect_refused(label, ["pack", "s.bin", *args], write={"s.bin": data}, needles=[needle],
                     nothing_written=["s.aps", "s.inc", "s_data.as"])

sys.exit(g.report())
