#!/usr/bin/env python3
"""How wlalink reads the lines of a link file (2026-12-10).

It read them with `fgets(tmp, 255, ...)`: a line of 255 characters or more was
cut in silence, its first part read as one line and the rest as the next one.
A path of 251 characters ended in "LOAD_FILE_DATA: Could not read all ... bytes
of ".../dir/"" (the file name cut away), and the rest of a cut line could name
another object of the current directory, or change the value of a
[definitions] line. make/common.mk writes the absolute paths of the objects,
so a project in a deep enough directory got there.

1. The objects `make` linked (the fixture's linkfile: the library's by
   absolute path, the project's own by relative path, made absolute here) copied
   into directories whose paths are about 400 and 1500 characters long, and
   linked again from those paths: the same ROM bytes as the short paths,
   and the deep ROM runs (`done` = $BEEF on luna).
2. Lines that do not fit are refused, never cut: a line longer than the
   buffer in [objects], in [sectionwriteorder] and in [ramsectionwriteorder]
   ("line longer than N characters", with file and line), a name longer than
   MAX_NAME_LENGTH on a line that fits ("a name longer than N characters"),
   the bound itself (a line of exactly N characters is read whole, N + 1 is not),
   and a cut [definitions] line, whose rest would have been an entry.

Assumes `make` produced link_long_line.sfc and its linkfile."""
from __future__ import annotations
import re
import shutil
import subprocess
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
sys.path.insert(0, str(REPO / "testing"))
from lib import TMP_ROOT, find_luna, assert_mem  # noqa: E402
ROM = HERE / "link_long_line.sfc"
LINKFILE = HERE / "linkfile"
WLALINK = REPO / "bin" / "wlalink"
WORK = TMP_ROOT / "link_long_line"
MAX_NAME_LENGTH = 2047          # wla-dx shared.h
LINE_MAX = MAX_NAME_LENGTH + 1024  # wlalink files.c, LINKFILE_LINE_LENGTH_MAX


def deep_dir(base: Path, length: int) -> Path:
    """A directory under base whose absolute path is at least `length` characters,
    made of components of at most 200 characters (the file system's limit is 255)."""
    d = base
    i = 0
    while len(str(d)) < length:
        d = d / (f"d{i}_" + "x" * 196)
        i += 1
    d.mkdir(parents=True, exist_ok=True)
    return d


def link(linkfile: Path, out: Path) -> subprocess.CompletedProcess:
    return subprocess.run([str(WLALINK), "-d", "-S", str(linkfile), str(out)],
                          cwd=linkfile.parent, capture_output=True, text=True)


def run() -> int:
    if not ROM.is_file() or not LINKFILE.is_file():
        sys.exit(f"ROM or linkfile missing in {HERE} (run `make` first)")
    fails = 0

    def check(ok: bool, what: str) -> None:
        nonlocal fails
        print(("PASS " if ok else "FAIL ") + what)
        fails += not ok

    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)

    lines = LINKFILE.read_text().splitlines()
    listed = [Path(x) for x in lines[1:] if x.strip()]
    check(lines[0] == "[objects]" and any(o.is_absolute() for o in listed),
          f"make wrote the absolute paths of the library's objects ({sum(o.is_absolute() for o in listed)} of {len(listed)})")
    objects = [o if o.is_absolute() else HERE / o for o in listed]

    # 1. the short paths, then the same objects from deep directories
    short = WORK / "short" / "linkfile"
    short.parent.mkdir()
    short.write_text("[objects]\n" + "\n".join(str(o) for o in objects) + "\n")
    r = link(short, short.with_name("out.sfc"))
    check(r.returncode == 0, "the short paths link" + ("" if r.returncode == 0 else ": " + r.stdout + r.stderr))
    ref = short.with_name("out.sfc").read_bytes() if r.returncode == 0 else b""

    for length in (400, 1500):
        d = deep_dir(WORK / f"deep{length}", length)
        paths = []
        for i, o in enumerate(objects):
            p = d / f"{i:02d}_{o.name}"
            shutil.copyfile(o, p)
            paths.append(str(p))
        longest = max(len(p) for p in paths)
        lf = WORK / f"deep{length}" / "linkfile"
        lf.write_text("[objects]\n" + "\n".join(paths) + "\n")
        out = lf.with_name("out.sfc")
        r = link(lf, out)
        same = r.returncode == 0 and out.read_bytes() == ref and ref != b""
        check(same, f"paths of up to {longest} characters link to the same ROM bytes as the short ones"
              + ("" if r.returncode == 0 else ": " + (r.stdout + r.stderr).strip()[:300]))
        if same and length == 1500:
            ok, detail = assert_mem(find_luna(), out, 1_000_000, [("done", "EFBE")])
            check(ok, "the ROM linked from the deep paths runs: done = $BEEF" + ("" if ok else ": " + detail))

    # 2. what does not fit is refused, with the file and the line
    obj = objects[0]
    too_long = "/" + "y" * (LINE_MAX + 10)
    cases = [
        ("objects", f"[objects]\n{obj}\n{too_long}\n", 3, rf"line longer than {LINE_MAX} characters"),
        ("comment", f"; {'c' * (LINE_MAX + 10)}\n[objects]\n{obj}\n", 1, rf"line longer than {LINE_MAX} characters"),
        ("name", f"[objects]\n/{'n' * (MAX_NAME_LENGTH + 100)}\n", 2,
         rf"a name longer than {MAX_NAME_LENGTH} characters"),
        # the bound: a line of exactly LINE_MAX characters is read whole (its one name is then too long),
        # one character more is refused as a line
        ("bound_fits", f"[objects]\n/{'b' * (LINE_MAX - 1)}\n", 2,
         rf"a name longer than {MAX_NAME_LENGTH} characters"),
        ("bound_over", f"[objects]\n/{'b' * LINE_MAX}\n", 2, rf"line longer than {LINE_MAX} characters"),
        ("definitions", f"[definitions]\nFOO {'1' * (LINE_MAX - 4)} 2\n[objects]\n{obj}\n", 2,
         rf"line longer than {LINE_MAX} characters"),
        ("sectionwriteorder", f"[sectionwriteorder]\nforce\n{'semisuperfree ' + ' ' * LINE_MAX}\n", 3,
         rf"line longer than {LINE_MAX} characters"),
        ("ramsectionwriteorder", f"[ramsectionwriteorder]\nforce\n{'free' + ' ' * (LINE_MAX + 10)}\n", 3,
         rf"line longer than {LINE_MAX} characters"),
    ]
    for name, text, line, message in cases:
        lf = WORK / f"refused_{name}" / "linkfile"
        lf.parent.mkdir()
        lf.write_text(text)
        r = link(lf, lf.with_name("out.sfc"))
        said = r.stdout + r.stderr
        want = re.compile(rf"linkfile:{line}: LOAD_FILES: {message}")
        check(r.returncode != 0 and want.search(said) is not None,
              f"{name}: refused at line {line} ({message})"
              + ("" if r.returncode != 0 and want.search(said) else ": exit "
                 + str(r.returncode) + ", " + said.strip()[:300]))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(run())
