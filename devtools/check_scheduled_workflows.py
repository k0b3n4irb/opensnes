#!/usr/bin/env python3
"""Refuse a scheduled or hand-started workflow that exists only off `main`.

GitHub runs `schedule` and `workflow_dispatch` from the default branch only: a
workflow file present on develop and absent from main never runs, and nothing
says so. A weekly suite sat like that, documented as weekly, until a review
found it (2026-11-19).

Usage: check_scheduled_workflows.py [--ref origin/main]
Exit 1 on a missing file. Without the ref (shallow clone, fork) the check is
skipped locally and fails in CI.
"""

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TRIGGER = re.compile(r"^\s+(schedule|workflow_dispatch)\s*:", re.M)


def git_ok(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True).returncode == 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--ref", default="origin/main")
    ref = ap.parse_args().ref

    if not git_ok("rev-parse", "--verify", "--quiet", ref + "^{commit}"):
        if os.environ.get("CI"):
            print(f"scheduled-workflows: FAIL, no ref {ref} in this clone (fetch it)")
            return 1
        print(f"scheduled-workflows: no ref {ref}, skipped (CI runs it)")
        return 0

    missing = []
    checked = 0
    for wf in sorted((ROOT / ".github" / "workflows").glob("*.yml")):
        found = TRIGGER.findall(wf.read_text(encoding="utf-8"))
        if not found:
            continue
        checked += 1
        path = wf.relative_to(ROOT).as_posix()
        if not git_ok("cat-file", "-e", f"{ref}:{path}"):
            missing.append((path, ", ".join(sorted(set(found)))))

    for path, triggers in missing:
        print(f"scheduled-workflows: FAIL, {path} declares {triggers} and is not on {ref}: "
              "GitHub will never start it. Put the triggers in a workflow that is on main, "
              "or have this one merged.")
    if not missing:
        print(f"scheduled-workflows: OK ({checked} workflows with a schedule or dispatch, all on {ref})")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
