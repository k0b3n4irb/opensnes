#!/usr/bin/env python3
"""scale.py — the dynamic engine's draw pass with many sprites changing frame.

One ROM per scene (scale.c, built under build/slotbench/scale_*), each also
built without any new frame (`still`) to separate the upload's cost from
the rest of the draw. Over frames FROM-TO on luna: the draw pass's master
cycles per frame and per pass (every oamDynamic*Draw symbol), the worst
frame, lag frames, main-loop turns (passes) per frame (1.00: no frame lost),
the new frames asked and taken per pass (a draw does not take a new frame
while the queue is full: its refresh flag stays set), and the cost of one
taken frame: (pass - still pass) / taken. It gates nothing: a report for a decision.

    python3 devtools/slotbench/scale.py [--region pal] [--json OUT]
"""
import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run  # noqa: E402  (sheets(), the frames, and find_luna)

WORK = run.REPO / "build" / "slotbench"
FROM_FRAME, TO_FRAME = 300, 600     # sc_asked (u16) stays below 65536 over it
SCENES = {
    # name: size pair, 32x32, 16x16, 8x8, every
    "64x16": ("OBJ_SIZE16_L32", 0, 64, 0, 1),
    "128x8": ("OBJ_SIZE8_L16", 0, 0, 128, 1),
    "16x32+64x16": ("OBJ_SIZE16_L32", 16, 64, 0, 1),
    "32x16half": ("OBJ_SIZE16_L32", 0, 32, 0, 2),
    "16x32": ("OBJ_SIZE16_L32", 16, 0, 0, 1),
    # under the NTSC budget: every frame asked is sent the next VBlank, the
    # queue is empty at each draw pass (the append alone, both engines)
    "8x16": ("OBJ_SIZE16_L32", 0, 8, 0, 1),
    "4x32": ("OBJ_SIZE16_L32", 4, 0, 0, 1),
}
DRAW = ("oamDynamic32Draw", "oamDynamic16Draw", "oamDynamic8Draw", "_o32d_", "_o16d_", "_o8d_")
REGION = []


def build(name, every):
    mode, n32, n16, n8, _ = SCENES[name]
    d = WORK / f"scale_{name.replace('+', '_')}_{every}"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    shutil.copy(HERE / "scale.c", d / "main.c")
    shutil.copy(HERE / "Makefile", d)
    run.write_sources(d, "mix", f"#define SC_MODE {mode}\n#define SC_N32 {n32}\n"
                      f"#define SC_N16 {n16}\n#define SC_N8 {n8}\n#define SC_EVERY {every}\n")
    r = subprocess.run(["make", f"OPENSNES={run.REPO}", "ASMSRC=sheets.asm"], cwd=d,
                       capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{name}: build failed\n{r.stdout[-2000:]}\n{r.stderr[-2000:]}")
    return d / "slotbench.sfc"


def peek(luna, rom, frame, labels):
    args = [luna, "state", str(rom), *REGION, "--no-render", "--until-frame", str(frame)]
    for label in labels:
        args += ["--peek", f"{label}:#2"]
    err = subprocess.run(args, capture_output=True, text=True, check=True).stderr
    vals = []
    for chunk in re.split(r"^peek ", err, flags=re.M)[1:]:
        data = []
        for line in chunk.splitlines()[1:]:
            m = re.match(r"\s+\$[0-9A-Fa-f]+\s+((?:[0-9A-Fa-f]{2}\s*)+)$", line)
            if m:
                data += [int(b, 16) for b in m.group(1).split()]
        vals.append(int.from_bytes(bytes(data), "little"))
    return dict(zip(labels, vals))


def measure(luna, rom):
    out = rom.with_suffix(".prof.json")
    subprocess.run([luna, "profile", str(rom), *REGION, "--from-frame", str(FROM_FRAME),
                    "--until-frame", str(TO_FRAME), "--out", str(out)],
                   check=True, capture_output=True)
    p = json.loads(out.read_text())
    frames = p["frames"]
    draw = sum(e["mclk"] for e in p["entries"]
               if any(e["symbol"].split("@")[0] == x or (x.endswith("_") and e["symbol"].startswith(x))
                      for x in DRAW)) / frames
    labels = ["sc_ticks", "sc_asked", "sc_taken"]
    a, b = peek(luna, rom, FROM_FRAME, labels), peek(luna, rom, TO_FRAME, labels)
    n = TO_FRAME - FROM_FRAME
    d = {k: (b[k] - a[k]) & 0xFFFF for k in labels}
    fs = p["frame_summary"]
    passes = d["sc_ticks"] or 1
    return {"draw": round(draw), "pass": round(draw * frames / passes),
            "active_max": fs["active_max"], "lag": fs["lag_frames"],
            "ticks_per_frame": round(d["sc_ticks"] / n, 2),
            "asked_per_pass": round(d["sc_asked"] / passes, 1),
            "taken_per_pass": round(d["sc_taken"] / passes, 1)}

if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--json")
    ap.add_argument("--region", choices=("ntsc", "pal"), default="ntsc")
    args = ap.parse_args()
    if args.region == "pal":
        REGION[:] = ["--force-region", "pal"]
    luna = run.find_luna()
    results = {}
    for name, (_, _, _, _, every) in SCENES.items():
        still = measure(luna, build(name, 0))
        row = measure(luna, build(name, every))
        row["still_pass"] = still["pass"]
        taken = row["taken_per_pass"]
        row["per_taken"] = round((row["pass"] - still["pass"]) / taken) if taken else None
        results[name] = row
    cols = list(next(iter(results.values())))
    print("scene".ljust(13), *(c[:12].rjust(12) for c in cols))
    for k, r in results.items():
        print(k.ljust(13), *(str(r[c]).rjust(12) for c in cols))
    if args.json:
        Path(args.json).write_text(json.dumps(results, indent=1) + "\n")
