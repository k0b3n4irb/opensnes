#!/usr/bin/env python3
"""Every immediate in compiled C is encoded at the width the CPU runs it.

On the 65816 the size of `#imm` follows M (A, memory) or X (index): `lda #`
is two bytes with an 8-bit accumulator, three with a 16-bit one. If the
encoding and the flag disagree, the CPU takes the wrong number of operand
bytes and runs the rest as an instruction: silent, often a wild jump.
cc65816 emitted `lda.w #sym` between a byte store's `sep #$20` and its
`rep #$20` (fixed 2026-12-08); this check reads the generated `*.c.asm`
and finds that whole class.

Two widths are followed through each function's text:
  - the CPU's: `sep` / `rep` (bits $20 and $10), `php` / `plp`, and at a
    label the width every way in agrees on (the fall-through, every branch
    and jump to it, the `.dw` of a jump table); ways in that disagree leave
    the width unknown;
  - the assembler's: WLA-DX sizes an immediate without a suffix from
    `.ACCU` / `.INDEX` and the `sep` / `rep` it reads in line order (it
    knows neither branches nor `plp`).
An immediate's encoded size is its suffix (`.b` 8, `.w` 16) or else the
assembler's width. A difference with the CPU's width, or an immediate
where the CPU's width is unknown, is a fault.

Usage:
  check_accu_width.py [PATH ...]   files or directories (searched for
                                   *.c.asm); default examples/ lib/ testing/
  check_accu_width.py --selftest
Exit 1 on a fault, naming file, line and function.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
A_OPS = {"lda", "adc", "sbc", "cmp", "and", "ora", "eor", "bit"}
X_OPS = {"ldx", "ldy", "cpx", "cpy"}
ENDS_FLOW = {"jmp", "jml", "bra", "brl", "rtl", "rts", "rti", "stp"}
BRANCHES = {"bcc", "bcs", "beq", "bne", "bmi", "bpl", "bvc", "bvs", "bra", "brl",
            "jmp", "jml"}
FUNC_RE = re.compile(r"^([A-Za-z_][\w.]*):\s*$")
LABEL_RE = re.compile(r"^(@[\w.]+):\s*$")
INSN_RE = re.compile(r"^([a-z]{3})(?:\.([bwl]))?(?:\s+(.*?))?\s*(?:;.*)?$")
UNKNOWN = "?"


def parse(lines: list[str]):
    """Split a .c.asm into functions: (name, [(lineno, kind, data)])."""
    funcs, cur, accu, index = [], None, 16, 16
    for n, raw in enumerate(lines, 1):
        line = raw.rstrip("\n")
        s = line.strip()
        if s.startswith(".ACCU"):
            accu = int(s.split()[1])
            if cur:
                cur[1].append((n, "accu", accu))
            continue
        if s.startswith(".INDEX"):
            index = int(s.split()[1])
            if cur:
                cur[1].append((n, "index", index))
            continue
        if s.startswith(".ENDS"):
            cur = None
            continue
        m = FUNC_RE.match(line)
        if m and not line.startswith("@"):
            cur = (m.group(1), [], accu, index)
            funcs.append(cur)
            continue
        if cur is None:
            continue
        m = LABEL_RE.match(line)
        if m:
            cur[1].append((n, "label", m.group(1)))
            continue
        anon = re.match(r"^([+]+|[-]+)(.*)$", line)
        if anon:
            cur[1].append((n, "anon", anon.group(1)))
            line = anon.group(2)
            if not line.strip():
                continue
        if s.startswith(".dw") and "@" in s:
            for tgt in re.findall(r"@[\w.]+", s):
                cur[1].append((n, "dw", tgt))
            continue
        if not line.startswith("\t"):
            continue
        m = INSN_RE.match(line.strip())
        if m:
            cur[1].append((n, "insn", (m.group(1), m.group(2), m.group(3) or "")))
    return funcs


def anon_target(items, i, ref):
    """Index of the anonymous label a `+`/`-` reference names."""
    step = 1 if ref[0] == "+" else -1
    j = i + step
    while 0 <= j < len(items):
        if items[j][1] == "anon" and items[j][2] == ref:
            return j
        j += step
    return None


def simulate(fn, label_in, report):
    """One walk of a function. label_in: label -> set of incoming widths
    (from branches, gathered by the previous walk). Returns the incoming
    widths this walk sees, keyed by label name or anon index."""
    name, items, accu0, index0 = fn
    cpu = (accu0, index0)        # (A width, X width) or UNKNOWN members
    wla = [accu0, index0]
    stack = []
    live = True                  # falls through to the next line
    seen: dict = {}
    jt_state = None
    faults = []

    def arrive(key, state):
        seen.setdefault(key, set()).add(state)

    for i, (n, kind, data) in enumerate(items):
        if kind == "accu":
            wla[0] = data
            continue
        if kind == "index":
            wla[1] = data
            continue
        if kind in ("label", "anon"):
            key = data if kind == "label" else ("anon", i)
            ins = set(label_in.get(key, set()))
            if live:
                ins.add(cpu)
            if not ins:
                ins = {(accu0, index0)}
            a = {s[0] for s in ins}
            x = {s[1] for s in ins}
            cpu = (a.pop() if len(a) == 1 else UNKNOWN, x.pop() if len(x) == 1 else UNKNOWN)
            live = True
            continue
        if kind == "dw":
            if jt_state is not None:
                arrive(data, jt_state)
            continue
        op, sfx, opnd = data
        if not live:
            live = True          # code after a jump that no label names
        if op in ("sep", "rep"):
            m = re.match(r"#\$([0-9A-Fa-f]+)", opnd)
            bits = int(m.group(1), 16) if m else 0x30
            a, x = cpu
            if bits & 0x20:
                a = 8 if op == "sep" else 16
                wla[0] = a
            if bits & 0x10:
                x = 8 if op == "sep" else 16
                wla[1] = x
            cpu = (a, x)
            continue
        if op == "php":
            stack.append(cpu)
            continue
        if op == "plp":
            cpu = stack.pop() if stack else (UNKNOWN, UNKNOWN)
            continue
        if opnd.startswith("#") and (op in A_OPS or op in X_OPS):
            k = 0 if op in A_OPS else 1
            enc = {"b": 8, "w": 16}.get(sfx, wla[k] if sfx is None else UNKNOWN)
            run = cpu[k]
            if run == UNKNOWN:
                faults.append((n, f"`{op}{'.' + sfx if sfx else ''} {opnd}` where "
                               f"{'A' if k == 0 else 'X'} is 8 bits on one way in and "
                               f"16 on another"))
            elif enc != run:
                faults.append((n, f"`{op}{'.' + sfx if sfx else ''} {opnd}` encoded "
                               f"{enc}-bit, run with a {run}-bit "
                               f"{'accumulator' if k == 0 else 'index'}"))
        if op in BRANCHES:
            tgt = opnd.split()[0] if opnd else ""
            if tgt.startswith("(@"):
                jt_state = cpu
            elif tgt.startswith("@"):
                arrive(tgt, cpu)
            elif tgt and set(tgt) <= {"+"} or tgt and set(tgt) <= {"-"}:
                j = anon_target(items, i, tgt)
                if j is not None:
                    arrive(("anon", j), cpu)
        if op in ENDS_FLOW:
            live = False
    if report:
        return seen, faults
    return seen, []


def check_function(fn):
    label_in: dict = {}
    for _ in range(6):           # to a fixed point: backward branches
        seen, _f = simulate(fn, label_in, False)
        if seen == label_in:
            break
        label_in = seen
    _, faults = simulate(fn, label_in, True)
    return faults


def check_text(text: str, where: str) -> list[str]:
    out = []
    for fn in parse(text.splitlines()):
        for n, msg in check_function(fn):
            out.append(f"{where}:{n}: {fn[0]}: {msg}")
    return out


def files(paths):
    for p in paths:
        p = Path(p)
        if p.is_dir():
            yield from sorted(p.rglob("*.c.asm"))
        elif p.is_file():
            yield p


HEAD = ".ACCU 16\n.INDEX 16\nf:\n\trep #$20\n"
SELFTEST = [
    # (name, text, must fail)
    ("the reported shape", HEAD + "\tsep #$20\n\tlda #4\n\tsta.l $004330\n"
     "\tlda.w #tab\n\tsta.l $004332\n\trep #$20\n\trtl\n.ENDS\n", True),
    ("the fix", HEAD + "\tsep #$20\n\tlda #4\n\tsta.l $004330\n"
     "\tlda.b #<(tab)\n\tsta.l $004332\n\trep #$20\n\trtl\n.ENDS\n", False),
    ("load before the sep", HEAD + "\tlda.w #tab\n\tsep #$20\n\tsta.l $004332\n"
     "\trep #$20\n\tand.w #$00FF\n\trtl\n.ENDS\n", False),
    ("a 16-bit immediate sized 8 bits", HEAD + "\tlda.b #4\n\trtl\n.ENDS\n", True),
    ("a branch from 8-bit code to a 16-bit label", HEAD
     + "\tsep #$20\n\tbne @x\n\trep #$20\n@x:\n\tlda.w #1\n\trtl\n.ENDS\n", True),
    ("plp back to 8 bits", HEAD + "\tsep #$20\n\tphp\n\trep #$20\n\tplp\n"
     "\tlda.b #3\n\trep #$20\n\trtl\n.ENDS\n", False),
    ("WLA does not follow plp", HEAD + "\tsep #$20\n\tphp\n\trep #$20\n\tplp\n"
     "\tlda #3\n\trep #$20\n\trtl\n.ENDS\n", True),
    ("WLA keeps 16 bits after plp", HEAD + "\tsep #$20\n\tphp\n\trep #$20\n\tplp\n"
     "\tlda.w #3\n\trtl\n.ENDS\n", True),
    ("anonymous labels in a straight line", HEAD
     + "\tcmp.w #$0080\n\tbcc +\n\tora.w #$FF00\n+\n\tlda.w #2\n\trtl\n.ENDS\n", False),
    ("a 16-bit index", HEAD + "\tcpx #0\n\tldy.w #2\n\trtl\n.ENDS\n", False),
    ("an 8-bit index sized 16", HEAD + "\tsep #$10\n\tldx.w #2\n\trep #$10\n"
     "\trtl\n.ENDS\n", True),
]


def selftest() -> int:
    bad = 0
    for name, text, must_fail in SELFTEST:
        got = bool(check_text(text, name))
        ok = got == must_fail
        print(("PASS " if ok else "FAIL ") + f"{name}: {'faults' if got else 'clean'}")
        bad += not ok
    return 1 if bad else 0


def main(argv) -> int:
    if "--selftest" in argv:
        return selftest()
    paths = argv or [REPO / "examples", REPO / "lib", REPO / "testing"]
    faults, n = [], 0
    for f in files(paths):
        n += 1
        faults += check_text(f.read_text(errors="replace"), str(f))
    for line in faults:
        print(line)
    print(f"check_accu_width: {n} files, {len(faults)} immediates sized against "
          f"the CPU's width" if faults else
          f"check_accu_width: {n} files, every immediate at the CPU's width")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
