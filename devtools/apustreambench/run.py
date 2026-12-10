#!/usr/bin/env python3
"""run.py — the apustream module on a generated stream, on luna.

Each run builds one ROM under build/apustreambench/<run>/ from main.c and a
stream generated here: 23 KB of a fixed byte pattern in entries of 18 to 189
bytes (9 x 2..21, a random draw from SEED), each entry in one of two ROM
banks at random, destinations back to back from APU RAM $1000, the tick
guard at GUARD bytes a tick (0: every entry ready at once). The ROM runs 950
frames; the line says the frames to the last entry done, the bytes a frame,
whether APU RAM $1000.. equals the stream (data_ok, diff = bytes that
differ), the vblank part's worst end line / lines / dots, the module's
counters. With the guard, the receiver is built with its log
(APUSTREAM_LOG): each entry's opening tick against its threshold.

    python3 devtools/apustreambench/run.py sweep     # deafness x late x region (30 runs)
    python3 devtools/apustreambench/run.py guard     # the tick guard (8 runs)
    python3 devtools/apustreambench/run.py phase     # the tick phase grid (PH)
    python3 devtools/apustreambench/run.py hold      # PAL, tick work over the picture's top: the
                                                     # head hold taken, runs of empty frames <= 6
                                                     # (exit 1 if not; in make tests)
    python3 devtools/apustreambench/run.py stop      # stopped mid-stream, a header left on
                                                     # port 3: the tick goes on (exit 1 if not)
    ... stop --receiver old_recv.spc700.asm          # the same against another receiver source
    python3 devtools/apustreambench/run.py one --deaf 286 --region pal [--late 2] [--ph 900] ...

    ... one --define APUSTREAM_SEQ0=32640   # the module from its source with a .DEFINE
                                            # (seqs cross the rebase at $8000; APUSTREAM_QN=256 ...)
    ... sweep --late-active 1                # a late frame skips the active part instead
    ... sweep --hdr3 1                       # 3-byte header records
    ... one --region pal --ph 2100 --perframe 400
                                            # each picture's rows and tick line (frames
                                            # with no row: the receiver deaf all picture)

A report, no gate. The grids are the ones of the probe the module comes
from, line for line, so the two can be compared. The throughput depends on
the tick's phase (PH) as much as on anything else: compare over phases.
"""
from __future__ import annotations

import argparse
import hashlib
import concurrent.futures as cf
import json
import os
import random
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna  # noqa: E402

WORK = REPO / "build" / "apustreambench"
TOTAL = 22950
FRAMES = 950
ARAM0 = 0x1000


def gen(work: Path, seed: int, guard: int, nbanks: int, hdr3: bool) -> int:
    """The probe's generator, same draws: lengths, banks, thresholds."""
    rnd = random.Random(seed)
    lens: list[int] = []
    while sum(lens) < TOTAL:
        lens.append(9 * rnd.randint(2, 21))
    total = sum(lens)
    d = bytes((29 * i + 0x5A + (i >> 8)) & 255 for i in range(total))
    blobs = [bytearray(), bytearray()]
    off, bank, dest, thr = [], [], [], []
    cum = 0
    for n in lens:
        b = rnd.randint(0, 1) if nbanks == 2 else 0
        off.append(len(blobs[b]))
        bank.append(b)
        dest.append(ARAM0 + cum)
        thr.append(cum // guard if guard else 0)
        blobs[b] += d[cum:cum + n]
        cum += n
    hdr = []
    for k, n in enumerate(lens):
        b = bank[k]
        rec = bytes([dest[k] & 255, dest[k] >> 8, 2 * (n // 3)]) + (b"" if hdr3 else b"\x00")
        hdr.append(len(blobs[b]))
        blobs[b] += rec
    for b, name in ((0, "blobA.bin"), (1, "blobB.bin")):
        (work / name).write_bytes(blobs[b] + bytes(max(0, 17000 - len(blobs[b]))))
    (work / "expect.bin").write_bytes(d)
    lab = ["blobB" if b else "blobA" for b in bank]
    out = ['ASSET_SECTION "bench_blobA"', 'blobA: .incbin "blobA.bin"', ".ENDS",
           'ASSET_SECTION "bench_blobB"', 'blobB: .incbin "blobB.bin"', ".ENDS",
           'ASSET_SECTION "bench_entries"', "bench_entries:"]
    for k, n in enumerate(lens):
        out.append(f"    .dw {lab[k]}+{hdr[k]}, {lab[k]}+{off[k]}")
        out.append(f"    .db :{lab[k]}, {n // 3}")
    out.append("bench_thr:")
    for i in range(0, len(thr), 16):
        out.append("    .dw " + ",".join(str(x) for x in thr[i:i + 16]))
    out.append(".ENDS")
    (work / "stream.asm").write_text("\n".join(out) + "\n")
    (work / "entries.json").write_text(json.dumps({"dest": dest, "thr": thr, "lens": lens}))
    return len(lens)


def build_receiver(work: Path, defines: list[str], source: str = "") -> str:
    """The receiver from its source, with the bench's defines (the log); "" or the error.

    Built in the work folder with relative names, so the link file holds a short
    line whatever the folder's path."""
    src = Path(source).resolve() if source else REPO / "lib" / "source" / "apustream_recv.spc700.asm"
    if not src.is_file():
        return f"receiver {src}: no such file"
    dflags = sum((["-D", x] for x in defines), [])
    (work / "recv.link").write_text("[objects]\nrecv.o\n")
    for cmd in ([str(REPO / "bin" / "wla-spc700"), "-I", str(REPO / "templates"), *dflags,
                 "-o", "recv.o", str(src)],
                [str(REPO / "bin" / "wlalink"), "-b", "recv.link", "apustream_recv.spc700.bin"]):
        p = subprocess.run(cmd, cwd=work, capture_output=True, text=True)
        if p.returncode != 0:
            out = (p.stdout + p.stderr).strip()[-1500:]
            return f"receiver {src}: {Path(cmd[0]).name} rc {p.returncode}: {out}"
    return ""


def run(cfg: dict) -> dict:
    name = "".join(ch if ch.isalnum() else "_" for ch in "_".join(f"{k}{v}" for k, v in sorted(cfg.items())))
    if len(name) > 100:
        # a receiver path or long defines: keep the folder name short, unique by a hash
        name = name[:80] + "_" + hashlib.sha1(name.encode()).hexdigest()[:12]
    work = WORK / name
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    for f in ("main.c", "Makefile"):
        shutil.copy(HERE / f, work / f)
    nent = gen(work, cfg["seed"], cfg["guard"], cfg["banks"], cfg["hdr3"])
    log = cfg["guard"] != 0 and not os.environ.get("APUSTREAMBENCH_NOLOG")
    (work / "scenario.h").write_text(
        f"#define TICK_WORK {cfg['deaf']}\n#define LATE {cfg['late']}\n#define LATE_ACTIVE {cfg['late_active']}\n"
        f"#define PH {cfg['ph']}\n#define NENT {nent}\n#define GUARD_LOG {int(log)}\n"
        f"#define STOP_AT {cfg['stop']}\n#define STOP_HDR {cfg['stop_hdr']}\n#define PERFRAME {cfg['perframe']}\n")
    mod = [f".DEFINE {d.replace('=', ' ', 1)}" for d in cfg["defs"].split(",") if d]
    make = ["make", "-s", f"OPENSNES={REPO}"]
    if mod or log or cfg["receiver"]:
        src = (REPO / "lib" / "source" / "apustream.asm").read_text()
        # the project's build wraps its own memory map around every .asm
        i, j = src.index(".ifdef SA1"), src.index(".endif\n.endif\n") + len(".endif\n.endif\n")
        src = src[:i] + src[j:]
        (work / "apustream_mod.asm").write_text("\n".join(mod) + "\n" + src)
        shutil.copy(REPO / "lib" / "source" / "apustream.c", work / "apustream_mod_c.c")
        err = build_receiver(work, ["APUSTREAM_LOG"] if log else [], cfg["receiver"])
        if err:
            return {"cfg": cfg, "error": err}
        make.append("MODSRC=1")
    p = subprocess.run(make, cwd=work, capture_output=True, text=True)
    if p.returncode != 0:
        return {"cfg": cfg, "error": (p.stdout + p.stderr)[-2000:]}
    peeks = ["r_fin:2", "r_boot:2", "r_done:2", "r_vmax:2", "r_v0:2", "r_vdur:2", "r_vdots:2",
             "r_stats:8", "r_vcal:2", "as_held:2"] + ([f"r_doneframe:#{2 * nent}"] if log else []) \
        + (["r_tk0:2", "r_tk1:2"] if cfg["stop"] else []) \
        + ([f"r_pf_code:#{pf}", f"r_pf_rows:#{pf}", f"r_pf_tick:#{pf}", f"r_pf_tline:#{pf}", f"r_pf_from:#{pf}"] if (pf := cfg["perframe"]) else [])
    cmd = [find_luna(), "state", str(work / "apustreambench.sfc"), "--force-region", cfg["region"],
           "--until-frame", str(FRAMES), "--no-render"]
    for pk in peeks:
        cmd += ["--peek", pk]
    cmd += ["--dump-aram", str(work / "aram.bin"), "--out", str(work / "o.json")]
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0:
        return {"cfg": cfg, "error": p.stderr[-2000:]}
    j = json.loads((work / "o.json").read_text())
    vals = [bytes.fromhex(x["bytes_hex"]) for x in j["peeks"]]
    w = lambda b, i=0: b[i] + 256 * b[i + 1]  # noqa: E731
    fin, boot, done, vmax, v0, vdur, vdots = (w(v) for v in vals[:7])
    st = vals[7]
    vcal = w(vals[8])
    held = w(vals[9])
    commits, bad, aborts, empty = (w(st, i) for i in (0, 2, 4, 6))
    a = (work / "aram.bin").read_bytes()
    e = (work / "expect.bin").read_bytes()
    got = a[ARAM0:ARAM0 + len(e)]
    res = {"cfg": cfg, "frames": fin, "bpf": len(e) // fin if fin else 0, "data_ok": got == e,
           "diff": sum(x != y for x, y in zip(got, e)), "boot": boot, "done": done, "vmax": vmax,
           "v0max": v0, "vlines": vdur, "vdots": vdots, "vcal": vcal, "commits": commits, "bad": bad,
           "aborts": aborts, "empty": empty, "total": len(e), "held": held}
    if cfg["stop"]:
        # ticks counted on the receiver's ports over the 120 frames after the stop
        ticks = (w(vals[-1]) - w(vals[-2])) & 0xFFFF
        expect = 120 * 50 // (50 if cfg["region"] == "pal" else 60)
        res.update(ticks_after_stop=ticks, ticks_expected=expect, ticks_ok=ticks >= expect * 9 // 10)
    if log:
        # entries open in seq order, which is the order they are seen done (by
        # frame; within a frame, one table, one bank: push order)
        ent = json.loads((work / "entries.json").read_text())
        df = [w(vals[10], 2 * k) for k in range(nent)]
        order = sorted((f, k) for k, f in enumerate(df) if f)
        late, early = [], 0
        for n, (_, k) in enumerate(order):
            x = (a[0x7000 + n] - ent["thr"][k]) & 255
            if x > 200:
                early += 1
            else:
                late.append(x)
        res.update(lateness_max=max(late, default=0), early=early, opened=f"{len(order)}/{nent}")
    if cfg["perframe"]:
        res["perframe"] = per_frame(work, vals[-5:], cfg["perframe"])
    if not os.environ.get("APUSTREAMBENCH_KEEP"):
        shutil.rmtree(work, ignore_errors=True)
    return res


def per_frame(work: Path, v: list[bytes], n: int) -> list[list[int]]:
    """[frame, rows the picture carried, ticks in it, tick line, watched from] for the first n frames.

    From the receiver's ports read at each vblank's start: the current entry's
    code ($80 | tag, entry k has tag k + 1, the virtual entry 0 tag 0) and
    rows, so the rows done so far are the rows of the entries before plus those."""
    m = [n_ // 3 for n_ in json.loads((work / "entries.json").read_text())["lens"]]
    code, rows, tick, tline, tfrom = v
    out, k, prev_total, prev_tick = [], -1, 0, None
    for f in range(n):
        tag = code[f] & 0x3F
        while ((k + 1) & 0x3F) != tag and k + 1 < len(m):
            k += 1
        total = sum(m[:k]) + rows[f] if k >= 0 else 0
        dt = (tick[f] - prev_tick) & 255 if prev_tick is not None else 0
        # the tick line was watched during picture f + 1 (the frame after this read)
        out.append([f + 1, total - prev_total, dt, tline[f - 1] if f else 255, tfrom[f - 1] if f else 0])
        prev_total, prev_tick = total, tick[f]
    return out


def line(r: dict) -> str:
    c = r["cfg"]
    head = (f"{c['region']} banks={c['banks']} deaf={c['deaf']} late_every={c['late']} guard={c['guard']} "
            f"ph={c['ph']}" + (" late_active" if c["late_active"] else "") + (" hdr3" if c["hdr3"] else "") + (f" defs={c['defs']}" if c["defs"] else ""))
    if "error" in r:
        return head + " ERROR " + r["error"].strip().splitlines()[-1]
    s = (f"{head} frames={r['frames']} B/frame={r['bpf']} data_ok={r['data_ok']} diff={r['diff']} "
         f"boot={r['boot']} done={r['done']:#x} bad={r['bad']} abort={r['aborts']} vmax={r['vmax']} "
         f"v0max={r['v0max']} vlines={r['vlines']} vdots={r['vdots']} vcal={r['vcal']} commits={r['commits']} empty={r['empty']} "
         f"held={r['held']}")
    if "ticks_ok" in r:
        s = (f"{head} stop_at={c['stop']} stop_hdr={c['stop_hdr']}"
             + (f" receiver={c['receiver']}" if c["receiver"] else "")
             + f" ticks_after_stop={r['ticks_after_stop']} (expected ~{r['ticks_expected']}) ticks_ok={r['ticks_ok']}")
    if "perframe" in r:
        pf = [x for x in r["perframe"] if x[0] <= r["frames"]]
        lost = streak = longest = 0
        for x in pf[1:]:                        # picture 1 precedes the stream
            streak = streak + 1 if x[1] <= 0 else 0
            lost += x[1] <= 0
            longest = max(longest, streak)
        s += (f"\n  perframe: {len(pf)} frames, {lost} with no row ({longest} in a row); rows/frame: "
              + " ".join(str(x[1]) for x in pf))
    if "early" in r:
        s += f" opened={r['opened']} lateness_max_ticks={r['lateness_max']} early={r['early']}"
    return s


def base(**kw) -> dict:
    cfg = dict(region="ntsc", deaf=286, late=0, guard=0, seed=1, banks=2, ph=0, hdr3=0, defs="", late_active=0,
               stop=0, stop_hdr=0, receiver="", perframe=0)
    cfg.update(kw)
    return cfg


def grid(name: str, a) -> list[dict]:
    extra = dict(hdr3=a.hdr3, defs=",".join(a.define), late_active=a.late_active, receiver=a.receiver,
                 perframe=a.perframe)
    if name == "stop":
        # stopped mid-stream, then nothing / the current header / another
        # header left on port 3: the tick must go on in every case
        return [base(region=r, stop=s, stop_hdr=h, **extra) for r in ("ntsc", "pal")
                for h in (0, 1, 2) for s in (10, 23)]
    if name == "hold":
        # PAL phases where the tick's work covers the top of the picture for
        # hundreds of frames: the head hold must be taken (held >= 1) and keep
        # the runs of empty frames short, APU RAM equal to the stream
        return [base(region="pal", deaf=d, ph=ph, **{**extra, "perframe": 400}) for d, ph in ((286, 2100), (700, 900))]
    if name == "sweep":
        return [base(region=r, deaf=d, late=lt, **extra) for r in ("ntsc", "pal")
                for d in (1, 100, 286, 400, 700) for lt in (0, 2, 5)]
    if name == "guard":
        return [base(region=r, late=lt, guard=125 if r == "ntsc" else 104, banks=b, **extra)
                for r in ("ntsc", "pal") for lt in (0, 2) for b in (2, 1)]
    if name == "phase":
        rows = [("ntsc", 700, 2), ("pal", 286, 0), ("pal", 700, 0)]
        return [base(region=r, deaf=d, late=lt, ph=ph, **extra) for r, d, lt in rows
                for ph in (0, 300, 900, 1500)]
    return [base(region=a.region, deaf=a.deaf, late=a.late, guard=a.guard, seed=a.seed, banks=a.banks,
                 ph=a.ph, stop=a.stop, stop_hdr=a.stop_hdr, **extra)]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("grid", choices=["sweep", "guard", "phase", "stop", "hold", "one"])
    ap.add_argument("--region", default="ntsc")
    ap.add_argument("--deaf", type=int, default=286)
    ap.add_argument("--late", type=int, default=0)
    ap.add_argument("--late-active", type=int, default=0,
                    help="a late frame skips the active part (the next vblank commits nothing), not the vblank part")
    ap.add_argument("--guard", type=int, default=0)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--banks", type=int, default=2)
    ap.add_argument("--ph", type=int, default=0)
    ap.add_argument("--hdr3", type=int, default=0, help="3-byte header records")
    ap.add_argument("--define", action="append", default=[], metavar="NAME=VALUE",
                    help="build the module from its source with this .DEFINE (APUSTREAM_SEQ0=$7F00, "
                         "APUSTREAM_QN=128, APUSTREAM_GAP=1 ...); repeatable")
    ap.add_argument("--stop", type=int, default=0,
                    help="stop the stream at this frame and count the receiver's ticks after it")
    ap.add_argument("--stop-hdr", type=int, default=0,
                    help="after the stop, leave on port 3: 0 nothing, 1 the current header, 2 another header")
    ap.add_argument("--receiver", default="",
                    help="build the receiver from this source instead of the library's (an older one, a fault)")
    ap.add_argument("--perframe", type=int, default=0, metavar="N",
                    help="record the receiver's ports at each vblank for the first N frames (<= 400): "
                         "the rows each picture carried")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--json", help="write the results here too")
    a = ap.parse_args()
    cfgs = grid(a.grid, a)
    with cf.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        results = list(ex.map(run, cfgs))
    for r in results:
        print(line(r))
    if a.json:
        Path(a.json).write_text(json.dumps(results, indent=1))
    # a report, except for the stop grid (a tick that stops after the stream is a
    # fault) and the hold grid (no head hold taken, a run of more than 6 empty
    # frames or APU RAM unlike the stream is a fault)
    if a.grid == "hold":
        def longest(r):
            pf = [x for x in r.get("perframe", []) if x[0] <= r["frames"]]
            run = best = 0
            for x in pf[1:]:
                run = run + 1 if x[1] <= 0 else 0
                best = max(best, run)
            return best
        bad = [r for r in results if "error" in r or not r["data_ok"] or r["held"] < 1 or longest(r) > 6]
        for r in bad:
            print("hold FAIL:", line(r).splitlines()[0])
        return 1 if bad else 0
    return 0 if all("error" not in r and r.get("ticks_ok", True) for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
