#!/usr/bin/env python3
"""Audio faults gate: ROMs whose sound must have no gap, no click, no
saturation and no voice cut, judged by `luna audio-check`.

The audio oracle (audio_regress.py) hashes the WAV: it says "the sound
changed", not "the sound is wrong". This gate asks luna's fault analyzer
the second question on ROMs written so that any fault is a defect:

- testing/fixtures/stress/apu_reset: a sine through a running echo, taken
  away twice by apuReset(). The APU_CHECK_RESET macro muted the DSP 10
  SPC700 cycles after its key-off until 2026-12-02: on that tree
  audio-check reports `gap 1 click 2` (one click per swap, the first with
  a gap); since, the release and the echo fade out first and it reports 0.
  The same run checks the state the macro leaves the S-DSP in before it
  jumps to the IPL: every FLG write of the run, in order, read from
  `luna state --dsp-trace`, must be the sequence below. The fixture runs
  the tone, resets, runs it again, resets, then a program that writes no
  DSP register, so the sequence is the tone's start-up (`$20`, `$00`)
  and the macro's last word (`$E0`), twice. `$E0` is soft reset + mute +
  echo writes off: the IPL boot ROM does not write FLG, and a program
  that switches to it should set FLG to `$E0` first (snesdev wiki, S-DSP
  registers, FLG). The macro wrote `$60` until 2026-12-02: the check
  then reports `FLG writes [20 00 60 20 00 60]`.

It drives luna and reads its verdict (luna_tooling.md: orchestration, not a
reimplementation): `luna state --audio-out --voice-wav-dir [--dsp-trace]`,
then `luna audio-check --voices-dir --fail-on gap,click,saturation,voice-cut`.

Run:  python3 testing/audio_faults.py
Exit 0 = every ROM clean, 1 = a fault or a missing ROM.
"""
from __future__ import annotations

import csv
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from lib import REPO_ROOT, TMP_ROOT, find_luna  # noqa: E402

# name -> (ROM relative to the repository, frames to capture, input script)
CASES = {
    "stress/apu_reset": ("testing/fixtures/stress/apu_reset/apu_reset.sfc", 300, None),
}

FAIL_ON = "gap,click,saturation,voice-cut"

# name -> every FLG ($6C) write of the run, in order (see the docstring)
FLG_WRITES = {
    "stress/apu_reset": [0x20, 0x00, 0xE0, 0x20, 0x00, 0xE0],
}


def flg_writes(trace: Path) -> list[int]:
    """The FLG values of a `luna state --dsp-trace` CSV, in write order."""
    def num(text: str) -> int:  # luna writes `$6C`
        return int(text.lstrip("$"), 16)

    out = []
    with trace.open(newline="") as f:
        for row in csv.DictReader(f):
            if num(row["reg"]) == 0x6C:
                out.append(num(row["value"]))
    return out


def check(luna: str, name: str, rom: Path, frames: int,
          script: str | None) -> tuple[bool, str]:
    TMP_ROOT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=TMP_ROOT) as td:
        wav = Path(td) / "out.wav"
        voices = Path(td) / "voices"
        trace = Path(td) / "dsp.csv"
        cmd = [luna, "state", str(rom), "--until-frame", str(frames),
               "--audio-out", str(wav), "--voice-wav-dir", str(voices),
               "--voice-wav-seconds", str(frames // 60 + 1)]
        if name in FLG_WRITES:
            cmd += ["--dsp-trace", str(trace)]
        if script:
            cmd += ["--input", script]
        run = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
        if run.returncode != 0:
            return False, f"luna state failed: {run.stderr.strip()[-300:]}"
        res = subprocess.run([luna, "audio-check", str(wav), "--voices-dir", str(voices),
                              "--fail-on", FAIL_ON], capture_output=True, text=True, timeout=120)
        report = (res.stdout + res.stderr).strip()
        ok = res.returncode == 0
        if name in FLG_WRITES:
            want = FLG_WRITES[name]
            got = flg_writes(trace)
            if got != want:
                ok = False
                fmt = lambda v: " ".join(f"{x:02X}" for x in v)  # noqa: E731
                report += (f"\nFLG writes [{fmt(got)}], expected [{fmt(want)}]"
                           " (APU_CHECK_RESET leaves FLG = $E0 before the IPL)")
        return ok, report


def main() -> int:
    luna = find_luna()
    bad = 0
    for name, (rel, frames, script) in CASES.items():
        rom = REPO_ROOT / rel
        if not rom.exists():
            print(f"MISSING {name}: {rel} (make fixtures)")
            bad += 1
            continue
        ok, report = check(luna, name, rom, frames, script)
        last = report.splitlines()[-1] if report else ""
        if ok:
            flg = "; FLG writes as expected" if name in FLG_WRITES else ""
            print(f"OK      {name}: {last}{flg}")
        else:
            bad += 1
            print(f"FAULT   {name}:")
            for line in report.splitlines():
                print(f"        {line}")
    print(f"audio faults: {len(CASES) - bad}/{len(CASES)} clean")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
