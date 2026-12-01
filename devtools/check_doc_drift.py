#!/usr/bin/env python3
"""Doc-drift sentinel for OpenSNES.

Compares anchored claims across multiple docs against the canonical sources of
truth, and exits non-zero if any drift is detected.

Anchored claims currently watched:

  1. ``lib/include/snes.h`` ``OPENSNES_VERSION_{MAJOR,MINOR,PATCH,STRING}``
     must match the head version in ``CHANGELOG.md`` (the topmost
     ``## [X.Y.Z]`` heading after ``## [Unreleased]``).

  2. ``ROADMAP.md`` "Current Status: post-vX.Y.Z" line must match
     ``CHANGELOG.md`` head — i.e. the in-development line cannot be more
     than one minor version behind the latest release.

  3. ``find examples -name 'main.c' | wc -l`` must match every "N example(s)"
     claim in active rule files (``.claude/rules/*.md``) and ``ROADMAP.md``.
     Historical entries in ``CHANGELOG.md`` are exempt — they freeze a
     past state.

  4. Public C function prototypes quoted in ``compiler/ABI.md`` must match
     the canonical declaration in ``lib/include/snes/*.h``. ABI.md is the
     canonical ABI reference; a stale prototype there makes its whole
     stack-offset table wrong. Caught historically as the ``oamSet`` worked
     example pinning a 6-arg ``(u8 id, u16 x, u16 y, u16 attr, u8 size,
     u16 tile)`` signature while the real API is the 7-arg ``(u16 id,
     u16 x, u16 y, u16 tile, u16 palette, u16 priority, u16 flags)`` —
     the entire offset table was off.

  6. Example paths quoted in onboarding docs (``ROADMAP.md``,
     ``examples/README.md``, ``docs/GETTING_STARTED.md``) must exist under
     ``examples/``. Caught historically as GETTING_STARTED pointing
     newcomers at ``memory/superfx_3d`` (real home:
     ``graphics/effects/superfx_3d``) and ROADMAP listing a ``sa1_speed``
     example that never existed.

  7. The per-category counts in ``examples/README.md``'s table must match
     the per-directory ``main.c`` count, and their sum the corpus total.
     Caught historically as the table summing to 53 under a "56 examples"
     header (basics said 4, was 6; games said 4, was 5).

  8. ``ROADMAP.md``'s footer ``*Last updated: YYYY-MM-DD`` date must not be
     older than the head release date in ``CHANGELOG.md``. Caught
     historically as a 2026-05-07 footer under a post-v0.26.0 status line
     (release dated 2026-07-02).

Count claims (check 3) are matched on a soft-wrapped view of each doc —
single newlines count as spaces — so a claim split across two lines
("54\\nworking examples") can no longer hide from the scan.

Why this exists: the v0.1.0-dev macro stuck at v0.16.0, the post-v0.13.0
ROADMAP stale by three minor versions, and the "53 examples" / "54 examples"
count drift across rules — all of these were caught by a 1-day external
review and would have been caught earlier by this script. See the related
``.claude/rules/doc_consistency.md`` and the lint job in ``.github/workflows/lint.yml``.

Usage:

    python3 devtools/check_doc_drift.py            # run all checks
    python3 devtools/check_doc_drift.py --fix      # autofix where safe (TBD)
    python3 devtools/check_doc_drift.py --quiet    # only print drift / errors

Exit codes:
    0   no drift
    1   drift detected (or invocation error)
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path


# --------------------------------------------------------------------------
# Helpers
# --------------------------------------------------------------------------

REPO_ROOT = Path(__file__).resolve().parent.parent


def repo_path(*parts: str) -> Path:
    return REPO_ROOT.joinpath(*parts)


class Drift(Exception):
    """A specific drift finding. Aggregated and reported at the end."""


# --------------------------------------------------------------------------
# Canonical truth: head version + examples count
# --------------------------------------------------------------------------

CHANGELOG_HEAD_RE = re.compile(
    r"^##\s*\[(?P<ver>\d+\.\d+\.\d+)\]\s*[—-]\s*(?P<date>\d{4}-\d{2}-\d{2})",
    re.MULTILINE,
)


def canonical_version() -> tuple[str, str]:
    """Return (version, date) of the head release in CHANGELOG.md.

    Skips ``## [Unreleased]`` if present.
    """
    text = repo_path("CHANGELOG.md").read_text(encoding="utf-8")
    for match in CHANGELOG_HEAD_RE.finditer(text):
        return match.group("ver"), match.group("date")
    raise SystemExit("CHANGELOG.md: no '## [X.Y.Z] - YYYY-MM-DD' heading found")


def canonical_examples_count() -> int:
    """Number of example ROMs (one ``main.c`` per example)."""
    examples = list(repo_path("examples").rglob("main.c"))
    return len(examples)


# --------------------------------------------------------------------------
# Check 1: snes.h version macros
# --------------------------------------------------------------------------

VERSION_RE = {
    "MAJOR": re.compile(r"#define\s+OPENSNES_VERSION_MAJOR\s+(\d+)"),
    "MINOR": re.compile(r"#define\s+OPENSNES_VERSION_MINOR\s+(\d+)"),
    "PATCH": re.compile(r"#define\s+OPENSNES_VERSION_PATCH\s+(\d+)"),
    "STRING": re.compile(r'#define\s+OPENSNES_VERSION_STRING\s+"([^"]+)"'),
}


def check_snes_h_version(canonical: str) -> list[str]:
    """Return drift messages for ``lib/include/snes.h`` version macros."""
    drifts: list[str] = []
    header = repo_path("lib/include/snes.h").read_text(encoding="utf-8")
    major, minor, patch = canonical.split(".")

    expected = {
        "MAJOR": major,
        "MINOR": minor,
        "PATCH": patch,
        "STRING": canonical,
    }

    for key, rx in VERSION_RE.items():
        match = rx.search(header)
        if not match:
            drifts.append(f"lib/include/snes.h: OPENSNES_VERSION_{key} macro missing")
            continue
        actual = match.group(1)
        if actual != expected[key]:
            drifts.append(
                f"lib/include/snes.h: OPENSNES_VERSION_{key} = {actual!r} "
                f"but CHANGELOG.md head is {expected[key]!r}"
            )
    return drifts


# --------------------------------------------------------------------------
# Check 2: ROADMAP.md "post-vX.Y.Z" line
# --------------------------------------------------------------------------

ROADMAP_STATUS_RE = re.compile(
    r"^## Current Status:\s*post-v(?P<ver>\d+\.\d+\.\d+)",
    re.MULTILINE,
)


def check_roadmap_status(canonical: str) -> list[str]:
    text = repo_path("ROADMAP.md").read_text(encoding="utf-8")
    match = ROADMAP_STATUS_RE.search(text)
    if not match:
        return ["ROADMAP.md: '## Current Status: post-vX.Y.Z' line not found"]
    actual = match.group("ver")
    if actual != canonical:
        return [
            f"ROADMAP.md: 'Current Status: post-v{actual}' but CHANGELOG.md "
            f"head is {canonical} — bump the line in the same release commit"
        ]
    return []


# The site's front page (docs/landing/index.html, copied to index.html by
# `make docs`) shows the version twice. It said v0.35.0 from 0.35 to 0.50
# (fifteen releases) before the docs review of 2026-10-18 saw it.
LANDING_VERSION_RE = re.compile(r">v(\d+\.\d+\.\d+)\b")


def check_landing_version(canonical: str) -> list[str]:
    path = repo_path("docs/landing/index.html")
    if not path.is_file():
        return []
    text = path.read_text(encoding="utf-8")
    found = [(text.count("\n", 0, m.start()) + 1, m.group(1))
             for m in LANDING_VERSION_RE.finditer(text)]
    if not found:
        return ["docs/landing/index.html: no version chip (>vX.Y.Z) found"]
    return [f"docs/landing/index.html:{line}: shows v{ver} but CHANGELOG.md "
            f"head is {canonical} — bump it in the same release commit"
            for line, ver in found if ver != canonical]


# --------------------------------------------------------------------------
# Check 3: examples count consistency across active docs
# --------------------------------------------------------------------------

# Look for "<N> example(s)" or "All <N> examples" in active docs.
# Active = ROADMAP.md + .claude/rules/*.md.
# Excluded = CHANGELOG.md (historical) and any docs/ tutorial that pins a
# past state intentionally.
COUNT_PATTERNS = [
    re.compile(r"\b(\d{2,3})\s+working\s+examples?\b", re.IGNORECASE),
    re.compile(r"\b(\d{2,3})\s+examples?\s+(?:cover|organized|across|from|by topic|as a)",
               re.IGNORECASE),
    re.compile(r"\bthrough\s+(\d{2,3})\s+examples?\b", re.IGNORECASE),  # "path through N examples"
    re.compile(r"\b(\d{2,3})\s+example\s+ROMs?\b", re.IGNORECASE),
    re.compile(r"\b(\d{2,3})\s+ROMs\s+organized\b", re.IGNORECASE),  # CLAUDE.md "89 ROMs organized by category"
    re.compile(r"\*\*(\d{2,3})\s+examples?\*\*", re.IGNORECASE),  # README bold table cell
    re.compile(r"\bAll\s+(\d{2,3})\s+examples?\b", re.IGNORECASE),
    re.compile(r"\ball\s+(\d{2,3})\s+examples\s+compile\s+cleanly\b", re.IGNORECASE),
    re.compile(r"\bExamples?\s*\((\d{2,3})\)", re.IGNORECASE),  # "### Examples (56)" heading
    re.compile(r"\((\d{2,3})\s*/\s*\d{2,3}\)"),   # "(56 / 56)" completion claim, numerator
    re.compile(r"\(\d{2,3}\s*/\s*(\d{2,3})\)"),   # ...and its denominator
    re.compile(r"\b\d{2,3}/(\d{2,3})\s+examples?\b", re.IGNORECASE),  # "54/56 examples" (Makefile comment)
    # Since 2026-10-18 (docs review): README's "88 examples — backgrounds,
    # sprites…" sat three lines under two correct "85", and the starter's
    # "ships **82 examples**", the site's "83 worked examples" and its
    # "83 / example ROMs" tile were in no file the anchor read.
    re.compile(r"\b(\d{2,3})\s+examples?\s*[—–]", re.IGNORECASE),     # "88 examples — backgrounds…"
    re.compile(r"\bships\s+(?:\*\*)?(\d{2,3})\s+examples?\b", re.IGNORECASE),  # "ships **82 examples**"
    re.compile(r"\b(\d{2,3})\s+worked\s+examples?\b", re.IGNORECASE),  # "83 worked examples"
    re.compile(r'class="n">(\d{2,3})</div>\s*<div class="l">example ROMs'),  # the landing page's stat tile
    # Targeted phrasings only (NOT a bare "\d examples") so prose like
    # "12 examples were flagged" in bank0_budget.md stays a non-match.
]

# Files where an example count is allowed to be stale (historical record).
COUNT_STALE_OK_GLOBS = ["CHANGELOG.md"]


def _gather_active_doc_paths() -> list[Path]:
    paths: list[Path] = [repo_path("ROADMAP.md"), repo_path("README.md")]
    # CLAUDE.md is what the agents read first (docs audit 2026-10-03, rec 8).
    if repo_path("CLAUDE.md").is_file():
        paths.append(repo_path("CLAUDE.md"))
    rules = repo_path(".claude/rules")
    if rules.is_dir():
        paths.extend(sorted(rules.glob("*.md")))
    # Onboarding docs that quote the corpus count (added 2026-06-23, TIER 1):
    # these are where a newcomer first reads "N examples". docs/ at large is NOT
    # scanned — some tutorials intentionally pin a past state.
    for rel in ("examples/README.md", "docs/EXAMPLES_BY_CATEGORY.md",
                "docs/LEARNING_PATH.md", "docs/mainpage.md",
                "starter/README.md", "docs/landing/index.html"):
        p = repo_path(rel)
        if p.is_file():
            paths.append(p)
    # Build, CI and harness files (since 2026-09-26, audit tests 11): their
    # comments quoted "54/56 examples" long after the corpus moved.
    for rel in ("Makefile", "testing/README.md"):
        p = repo_path(rel)
        if p.is_file():
            paths.append(p)
    workflows = repo_path(".github/workflows")
    if workflows.is_dir():
        paths.extend(sorted(workflows.glob("*.yml")))
    return paths


def soft_wrap(text: str) -> str:
    """Offset-preserving soft-wrap: a single newline (not part of a blank
    line) becomes a space, so a claim split across two lines still matches,
    while paragraph breaks keep unrelated sentences apart. Caught
    historically as ROADMAP's "54\\nworking examples" hiding from the
    line-by-line scan."""
    chars = list(text)
    n = len(text)
    for i, ch in enumerate(text):
        if ch != "\n":
            continue
        prev_nl = i > 0 and text[i - 1] == "\n"
        next_nl = i + 1 < n and text[i + 1] == "\n"
        if not prev_nl and not next_nl:
            chars[i] = " "
    return "".join(chars)


def check_examples_count(canonical: int) -> list[str]:
    seen: set[tuple[str, int, int]] = set()
    drifts: list[str] = []
    for path in _gather_active_doc_paths():
        if path.name in COUNT_STALE_OK_GLOBS:
            continue
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8")
        wrapped = soft_wrap(text)
        for rx in COUNT_PATTERNS:
            for m in rx.finditer(wrapped):
                count = int(m.group(1))
                # Skip obviously-irrelevant numbers (e.g. "all 256 colours").
                if count < 10 or count > 999:
                    continue
                if count == canonical:
                    continue
                # soft_wrap preserves offsets, so the match position maps
                # back to the original line number.
                lineno = text.count("\n", 0, m.start(1)) + 1
                rel = str(path.relative_to(REPO_ROOT))
                key = (rel, lineno, count)
                if key in seen:
                    continue
                seen.add(key)
                drifts.append(
                    f"{rel}:{lineno}: claims {count} example(s) but "
                    f"`find examples -name main.c | wc -l = {canonical}` — "
                    f"update the line or, if it's an off-by-one drift, "
                    f"replace the number with `<run --list>`-style language"
                )
    return drifts


# --------------------------------------------------------------------------
# Check 5: phantom API in onboarding docs (added 2026-06-23, TIER 1)
# A function CALLED in a ```c block of an onboarding doc must exist in the
# public headers — else the newcomer's first program fails to link. Caught
# historically as `consoleDrawText()` in GETTING_STARTED.md ("your first
# program") and `audioPlaySample(channel, data, size, pitch)` in TROUBLESHOOTING.
# --------------------------------------------------------------------------

PHANTOM_DOC_PATHS = ["docs/GETTING_STARTED.md", "docs/TROUBLESHOOTING.md",
                     "docs/API_INDEX.md"]

# Control-flow + common C stdlib identifiers that appear as `name(` but are not
# SDK API (so they are not "phantom").
_PHANTOM_ALLOW = {
    "if", "for", "while", "switch", "return", "sizeof", "do", "else", "main",
    "defined", "memcpy", "memset", "memmove", "malloc", "calloc", "realloc",
    "free", "printf", "sprintf", "snprintf", "strlen", "strcpy", "strncpy",
    "strcmp", "abs",
}


def _public_api_names() -> set[str]:
    """Identifiers declared as functions / function-like macros in the headers."""
    names: set[str] = set()
    inc = repo_path("lib/include")
    for hdr in list(inc.glob("snes.h")) + sorted(inc.glob("snes/*.h")):
        text = hdr.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", text):
            names.add(m.group(1))
    return names


def phantom_names_in_code(code: str, api: set[str]) -> list[str]:
    """Pure core (unit-testable): SDK-shaped calls in `code` not in `api`.

    Strips comments, ignores locally-defined functions, control flow, and common
    stdlib; only considers lowerCamel (oamSet) / CapWord (WaitForVBlank) names so
    UPPER_CASE macros (KEY_*, OBJSEL) and casts are never flagged.
    """
    code = _strip_c_comments(code)
    defined = set(re.findall(r"\b(?:void|u8|u16|s16|u32|int|static)\s+(\w+)\s*\(", code))
    bad: list[str] = []
    for m in re.finditer(r"\b([a-zA-Z_]\w*)\s*\(", code):
        name = m.group(1)
        if not re.match(r"^[a-z][A-Za-z0-9]*$|^[A-Z][a-z]\w*$", name):
            continue
        if name in api or name in _PHANTOM_ALLOW or name in defined:
            continue
        bad.append(name)
    return bad


def check_phantom_api() -> list[str]:
    api = _public_api_names()
    drifts: list[str] = []
    for rel in PHANTOM_DOC_PATHS:
        path = repo_path(rel)
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8")
        for block in re.findall(r"```c\b(.*?)```", text, re.DOTALL):
            for name in phantom_names_in_code(block, api):
                idx = text.find(name + "(")
                lineno = text[:idx].count("\n") + 1 if idx >= 0 else 0
                drifts.append(
                    f"{rel}:{lineno}: `{name}(...)` called in a C snippet but not "
                    f"declared in lib/include/snes/*.h — phantom API (won't link)."
                )
    return drifts


# --------------------------------------------------------------------------
# Check 6: example paths quoted in onboarding docs must exist
# --------------------------------------------------------------------------

EXAMPLE_PATH_DOC_PATHS = ["ROADMAP.md", "examples/README.md",
                          "docs/GETTING_STARTED.md",
                          "docs/API_INDEX.md"]

# Backticked `category/name` paths and relative markdown links like
# [text/hello_world](text/hello_world/). The category filter (first segment
# must be a real examples/ subdirectory) keeps lib/, docs/, tools/ paths out.
_EXAMPLE_PATH_RES = [
    re.compile(r"`([a-z0-9_]+(?:/[a-z0-9_]+)+)`"),
    re.compile(r"\]\(([a-z0-9_]+(?:/[a-z0-9_]+)+)/?\)"),
    # docs/ pages link out of their own directory: `](../examples/cat/name/)`
    re.compile(r"\]\(\.\./examples/([a-z0-9_]+(?:/[a-z0-9_]+)+)/?\)"),
]


def extract_example_paths(text: str, categories: set[str]) -> list[tuple[str, int]]:
    """Pure core (unit-testable): (path, lineno) of every quoted example path."""
    out: list[tuple[str, int]] = []
    for rx in _EXAMPLE_PATH_RES:
        for m in rx.finditer(text):
            path = m.group(1)
            if path.split("/")[0] in categories:
                out.append((path, text.count("\n", 0, m.start(1)) + 1))
    return out


def check_example_paths() -> list[str]:
    ex_root = repo_path("examples")
    if not ex_root.is_dir():
        return []
    categories = {p.name for p in ex_root.iterdir() if p.is_dir()}
    drifts: list[str] = []
    seen: set[tuple[str, str]] = set()
    for rel in EXAMPLE_PATH_DOC_PATHS:
        doc = repo_path(rel)
        if not doc.is_file():
            continue
        text = doc.read_text(encoding="utf-8")
        for path, lineno in extract_example_paths(text, categories):
            if (ex_root / path).is_dir() or (rel, path) in seen:
                continue
            seen.add((rel, path))
            drifts.append(
                f"{rel}:{lineno}: references `{path}` but examples/{path} "
                f"does not exist — fix the path or drop the reference"
            )
    return drifts


# --------------------------------------------------------------------------
# Check 7: examples/README.md per-category counts vs the filesystem
# --------------------------------------------------------------------------

_CATEGORY_ROW_RE = re.compile(r"\|\s*\[(\w+)/\]\([^)]+\)\s*\|\s*(\d+)\s*\|")


def parse_category_rows(text: str) -> dict[str, int]:
    """Pure core (unit-testable): {category: claimed count} from the table."""
    return {m.group(1): int(m.group(2)) for m in _CATEGORY_ROW_RE.finditer(text)}


def check_category_sums(canonical: int) -> list[str]:
    doc = repo_path("examples/README.md")
    if not doc.is_file():
        return []
    rows = parse_category_rows(doc.read_text(encoding="utf-8"))
    if not rows:
        return ["examples/README.md: category table not found (parser drift?)"]
    drifts: list[str] = []
    for cat, claimed in rows.items():
        cat_dir = repo_path("examples", cat)
        actual = len(list(cat_dir.rglob("main.c"))) if cat_dir.is_dir() else 0
        if actual != claimed:
            drifts.append(
                f"examples/README.md: category [{cat}/] claims {claimed} "
                f"example(s) but the directory holds {actual}"
            )
    total = sum(rows.values())
    if total != canonical:
        drifts.append(
            f"examples/README.md: category rows sum to {total} but the corpus "
            f"holds {canonical} examples — a row is stale"
        )
    return drifts


# --------------------------------------------------------------------------
# Check 8: ROADMAP footer date must not predate the head release
# --------------------------------------------------------------------------

ROADMAP_FOOTER_RE = re.compile(r"\*Last updated:\s*(\d{4}-\d{2}-\d{2})")


def check_roadmap_footer_date(canonical_date: str) -> list[str]:
    text = repo_path("ROADMAP.md").read_text(encoding="utf-8")
    m = ROADMAP_FOOTER_RE.search(text)
    if not m:
        return ["ROADMAP.md: footer '*Last updated: YYYY-MM-DD' not found"]
    footer = m.group(1)
    # ISO dates compare correctly as strings.
    if footer < canonical_date:
        return [
            f"ROADMAP.md: footer says 'Last updated: {footer}' but the head "
            f"release in CHANGELOG.md is dated {canonical_date} — the footer "
            f"must move with (or after) each release"
        ]
    return []


# --------------------------------------------------------------------------
# Check 9: stale pre-A6 bank-assumption comments in hand-written ASM
# --------------------------------------------------------------------------

# Post-A6, every lib ASM function reads the source bank from the far
# pointer's bank byte — prose claiming a bank $00 assumption or 16-bit-only
# pointers describes the pre-A6 world. dma.asm's "BANK LIMITATION" header
# survived two chantiers this way (the ABI lint only reads `lda N,s`
# annotations, never prose).
_STALE_BANK_COMMENT_RE = re.compile(
    r"assumes?[^\n]*bank \$00|only passes 16-bit pointers", re.IGNORECASE)


def check_asm_bank_comments() -> list[str]:
    drifts: list[str] = []
    src = repo_path("lib/source")
    if not src.is_dir():
        return []
    for asm in sorted(src.glob("*.asm")):
        text = asm.read_text(encoding="utf-8", errors="replace")
        m = _STALE_BANK_COMMENT_RE.search(text)
        if m:
            lineno = text.count("\n", 0, m.start()) + 1
            drifts.append(
                f"lib/source/{asm.name}:{lineno}: comment claims a pre-A6 "
                f"bank-$00 / 16-bit-pointer limitation — post-A6 the bank is "
                f"read from the far pointer; fix the prose (see compiler/ABI.md)"
            )
    return drifts


# --------------------------------------------------------------------------
# Check: no example teaches a bug that is fixed or never existed
#
# The examples audit of 2026-10-03 (F_examples.md PF4) found six comments
# and README lines still teaching the pre-A6 bank-$00 constraint, a
# "logical shift" the compiler never did, a string spill that #127.3 ended
# and a stale cost figure. Prose like this outlives the fix by months
# because no gate reads it; these motifs are the ones found, kept short so
# an explanation of the history ("said hdmaSetup needed them in the code
# bank") does not trip them.
# --------------------------------------------------------------------------
_STALE_EXAMPLE_CLAIMS = [
    (re.compile(r"framesize\s*=\s*158|158-byte framesize"), "a cost figure of an earlier oamSet"),
    (re.compile(r"uses logical shift|logical shift \(LSR\)"), "cc65816 shifts signed values arithmetically"),
    (re.compile(r"assumes? bank \$00", re.IGNORECASE), "pre-A6: the bank is read from the far pointer"),
    (re.compile(r"spills? to bank 1|spill to bank \$01", re.IGNORECASE), "since #127.3 const data lives in the asset banks and is read far"),
    (re.compile(r"must be in bank \$00 WRAM", re.IGNORECASE), "a plain global sits below $2000 by the compiler's rule; the lib reads the pointer's bank"),
    (re.compile(r"due to a compiler quirk", re.IGNORECASE), "name the bug or drop the claim"),
    # 2026-10-15, examples review before 1.0
    (re.compile(r"refreshed every scanline", re.IGNORECASE),
     "an HDMA register keeps its value: \"write once, then wait\" (snesdev wiki); repeat mode is for values that change"),
    (re.compile(r"bank-\$00-hardcoded", re.IGNORECASE),
     "every C read of const data is a far read (#121, #127.3)"),
    (re.compile(r"right-to-left (?:push|order)|cproc right-to-left", re.IGNORECASE),
     "cc65816 pushes arguments left to right (compiler/ABI.md)"),
    (re.compile(r"CANNOT be read from C"), "C reads const data far and RAM above $2000 through FAR"),
    (re.compile(r"\b(?:gfx4snes|tmx2snes|wav2brr|aseprite2snes|font2snes|img2snes|palplan)\b"),
     "a retired converter: the opensnes-* tools replace it (docs/tools/legacy.md)"),
    (re.compile(r"make -C \S+ smconv|\bsmconv\s+-[a-z]"),
     "music is built by opensnes-music from res/soundbank.toml"),
]


def _example_build_output(path: Path) -> bool:
    """A file the build writes in an example's folder (the compiler's .c.asm,
    the wrappers, the generated assets), not one somebody wrote."""
    n = path.name
    return (n.endswith((".c.asm", ".wrap.asm", "_data.as")) or n in (
        "project_hdr.asm", "project_sa1_boot.asm", "assets_gen.asm", "soundbank.asm")
        or "/build/" in path.as_posix() or not _git_tracked(path))


_TRACKED: set[str] | None = None


def _git_tracked(path: Path) -> bool:
    """Whether git tracks the file (an untracked file in an example is a build
    output); everything counts as tracked outside a git checkout."""
    global _TRACKED
    if _TRACKED is None:
        import subprocess
        try:
            out = subprocess.run(["git", "ls-files", "examples"], cwd=repo_path(),
                                 capture_output=True, text=True, check=True).stdout
            _TRACKED = set(out.splitlines())
        except (OSError, subprocess.CalledProcessError):
            _TRACKED = set()
    if not _TRACKED:
        return True
    return path.relative_to(repo_path()).as_posix() in _TRACKED


def check_example_stale_claims() -> list[str]:
    drifts: list[str] = []
    root = repo_path("examples")
    if not root.is_dir():
        return []
    for path in sorted(p for p in root.rglob("*")
                       if (p.suffix in (".c", ".h", ".md", ".asm") or p.name == "Makefile")
                       and p.is_file() and not _example_build_output(p)):
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        # a claim may wrap onto the next line of a comment ("assumes\n * bank $00"):
        # match each line joined with the next, comment leaders stripped
        for i, line in enumerate(lines):
            nxt = lines[i + 1].strip().lstrip("*/ ").strip() if i + 1 < len(lines) else ""
            probe = line.strip().lstrip("*/ ") + " " + nxt
            for rx, why in _STALE_EXAMPLE_CLAIMS:
                m = rx.search(probe)
                if m and (rx.search(line) or not rx.search(nxt)):
                    drifts.append(
                        f"{path.relative_to(repo_path())}:{i + 1}: teaches a stale claim "
                        f"('{m.group(0)}') — {why}"
                    )
                    break
    return drifts


# --------------------------------------------------------------------------
# Check: OAM address and HDMA count byte are taught right
#
# OAMADD ($2102/$2103) is a WORD address: sprite N starts at word 2N, so
# `REG_OAMADDL = N * 4` aims at sprite 2N (and overflows from N >= 64).
# The HDMA count byte is not "bit 7 = repeat, bits 0-6 = count": $80 is 128
# lines without repeat (rag-partner finding, 2026-11-04, both in the docs).
# --------------------------------------------------------------------------

_OAMADD_BYTES_RE = re.compile(r"OAMADD[LH]?\s*=\s*[^;\n]*\*\s*4\b")
_HDMA_COUNT_RE = re.compile(r"bit 7 = repeat mode, bits 0-6 = count")


def check_oam_hdma_claims() -> list[str]:
    drifts: list[str] = []
    files: list[Path] = []
    for sub, pats in (("docs", ("*.md",)), ("lib/include", ("*.h",)),
                      ("lib/source", ("*.c", "*.h")), ("examples", ("*.c", "*.h", "*.md"))):
        root = repo_path(sub)
        for pat in pats:
            files += [f for f in root.rglob(pat)
                      if "build" not in f.relative_to(root).parts
                      and (sub != "examples" or not _example_build_output(f))]
    for path in sorted(set(files)):
        for i, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines()):
            if _OAMADD_BYTES_RE.search(line):
                drifts.append(f"{path.relative_to(repo_path())}:{i + 1}: OAMADD is a word "
                              f"address (sprite N = word N * 2), not N * 4 bytes")
            if _HDMA_COUNT_RE.search(line):
                drifts.append(f"{path.relative_to(repo_path())}:{i + 1}: HDMA count byte: "
                              f"$01-$80 no repeat (1-128 lines), $81-$FF repeat (1-127)")
    return drifts


# --------------------------------------------------------------------------
# Check: example screenshot basenames must be unique across READMEs
#
# Doxygen flattens every markdown-referenced image into the single html/
# output dir keyed by BASENAME. Two example READMEs referencing the same
# basename (the historical `screenshot.png`) collide there — one image ends
# up served on every page (the Mario-on-audio-pages bug). Enforce that each
# example's screenshot has a unique basename so the collision cannot return.
# --------------------------------------------------------------------------

_README_IMG_RE = re.compile(r"!\[[^\]]*\]\(([^)]+?\.png)\)")


def _doxyfile_image_path_dirs() -> set[str]:
    """The set of directories (repo-relative) listed in Doxyfile IMAGE_PATH."""
    dox = repo_path("docs/Doxyfile")
    if not dox.is_file():
        return set()
    text = dox.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"^IMAGE_PATH\s*=(.*?)(?=^\S|\Z)", text, re.M | re.S)
    if not m:
        return set()
    dirs = set()
    for tok in m.group(1).replace("\\", " ").split():
        # IMAGE_PATH entries are relative to docs/, e.g. ../examples/text/foo
        dirs.add(tok.lstrip("./").replace("../", "", 1) if tok.startswith("../")
                 else tok)
    return dirs


def check_screenshot_basenames() -> list[str]:
    ex_root = repo_path("examples")
    if not ex_root.is_dir():
        return []
    image_dirs = _doxyfile_image_path_dirs()
    seen: dict[str, str] = {}
    drifts: list[str] = []
    for readme in sorted(ex_root.rglob("README.md")):
        text = readme.read_text(encoding="utf-8", errors="replace")
        rel = readme.relative_to(repo_path("."))
        exdir = readme.parent
        exrel = exdir.relative_to(repo_path(".")).as_posix()
        for m in _README_IMG_RE.finditer(text):
            ref = m.group(1)
            base = ref.rsplit("/", 1)[-1]
            # 1. unique basename (Doxygen flattens by basename)
            if base in seen:
                drifts.append(
                    f"{rel}: screenshot basename '{base}' also used by "
                    f"{seen[base]} — Doxygen flattens images by basename, so "
                    f"identical names collide site-wide. Name it after the "
                    f"example's folder (e.g. <example>.png)."
                )
            else:
                seen[base] = str(rel)
            # 2. the referenced image file must exist
            if "/" not in ref and not (exdir / ref).is_file():
                drifts.append(
                    f"{rel}: references screenshot '{ref}' but the file does "
                    f"not exist in {exrel}/."
                )
            # 3. the example dir must be in Doxyfile IMAGE_PATH, or Doxygen
            #    (which does not recurse IMAGE_PATH) will not copy the image.
            if image_dirs and exrel not in image_dirs:
                drifts.append(
                    f"{rel}: {exrel} references a screenshot but is not in "
                    f"docs/Doxyfile IMAGE_PATH — the image will not be copied "
                    f"to the site. Add '../{exrel}' to IMAGE_PATH."
                )
    return drifts


# --------------------------------------------------------------------------
# Check 4: ABI.md C prototypes vs canonical headers
# --------------------------------------------------------------------------

HEADER_DIR = "lib/include/snes"

# A C function prototype: <return type> <name>(<params>);
#
# Deliberately strict to avoid matching prose with parentheses:
#   * the return type and name sit on a single line (no newline in `ret`,
#     none between `name` and `(`) — a real declaration never wraps there;
#   * the parameter list admits only the characters of an actual param list
#     (identifiers, whitespace, `*`, `,`, `[]`) — backticks, prose
#     punctuation and nested `(` are excluded, so a sentence like
#     ``handshakes (`vblank_flag`, ...)`` can never be mistaken for one.
# Function-pointer params are not modelled (the SDK has none); such a
# prototype simply won't match and is skipped rather than mis-parsed.
_C_PROTO_RE = re.compile(
    r"(?P<ret>[A-Za-z_][\w \t\*]*?)\b(?P<name>[A-Za-z_]\w*)[ \t]*"
    r"\((?P<params>[\w\s\*,\[\]]*)\)[ \t]*;",
)

# C block/line comments stripped before prototype scanning.
_C_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)
_C_LINE_COMMENT_RE = re.compile(r"//[^\n]*")


def _strip_c_comments(text: str) -> str:
    """Blank out C comments while preserving offsets and line numbering.

    Each comment is replaced by spaces and its own newlines, so a match's
    ``start()`` still maps to the right line in the original text.
    """
    def _blank(m: re.Match) -> str:
        return "".join("\n" if ch == "\n" else " " for ch in m.group(0))

    text = _C_BLOCK_COMMENT_RE.sub(_blank, text)
    text = _C_LINE_COMMENT_RE.sub(_blank, text)
    return text


def _is_typed_param_list(params: str) -> bool:
    """True if every parameter looks like a typed declaration (``type name``).

    This is what separates a real prototype (``oamSet(u16 id, u16 x, ...)``)
    from a *call* in a code block (``oamSet(0, 100, ...)``) or a fenced-code
    language tag bleeding into the match. Function-call arguments are bare
    literals / dotted expressions with no ``type name`` shape.
    """
    s = params.strip()
    if s == "" or s == "void":
        return True
    for p in s.split(","):
        toks = re.sub(r"\*", " * ", p).split()
        idents = [t for t in toks if t != "*"]
        # Need at least a type token and a name token, both plain C identifiers.
        if len(idents) < 2:
            return False
        if not re.fullmatch(r"[A-Za-z_]\w*", idents[0]):
            return False
        if not re.fullmatch(r"[A-Za-z_]\w*", idents[-1]):
            return False
    return True


def _normalize_param(decl: str) -> str:
    """Normalize one parameter declaration to a canonical 'type name' string."""
    decl = decl.strip()
    if not decl or decl == "void":
        return ""
    # Trailing identifier is the parameter name; the rest is the type.
    m = re.search(r"([A-Za-z_]\w*)\s*$", decl)
    if not m:
        return re.sub(r"\s+", " ", decl)
    name = m.group(1)
    typ = decl[: m.start()].strip()
    typ = re.sub(r"\s*\*\s*", " *", typ)  # canonical pointer spacing
    typ = re.sub(r"\s+", " ", typ).strip()
    if not typ:  # bare type with no name (e.g. unnamed); keep as type only
        return name
    return f"{typ} {name}"


def _normalize_signature(ret: str, name: str, params: str) -> str:
    ret = re.sub(r"\s*\*\s*", " *", ret)
    ret = re.sub(r"\s+", " ", ret).strip()
    parts = [p for p in (_normalize_param(p) for p in params.split(",")) if p]
    return f"{ret} {name}({', '.join(parts)})"


def _header_signatures() -> dict[str, tuple[str, str]]:
    """Map public function name -> (normalized signature, source 'file').

    If a name is declared in more than one header, the first wins and the
    duplicate is ignored (the ABI doc references a single canonical decl).
    """
    sigs: dict[str, tuple[str, str]] = {}
    hdr_dir = repo_path(HEADER_DIR)
    if not hdr_dir.is_dir():
        return sigs
    for hdr in sorted(hdr_dir.glob("*.h")):
        text = _strip_c_comments(hdr.read_text(encoding="utf-8"))
        for m in _C_PROTO_RE.finditer(text):
            name = m.group("name")
            ret = m.group("ret").strip()
            params = m.group("params")
            # Skip control-flow keywords masquerading as return types and
            # anything that doesn't look like a declaration (e.g. 'if (...)').
            if ret in ("", "return", "if", "while", "for", "switch", "sizeof"):
                continue
            if not _is_typed_param_list(params):
                continue
            norm = _normalize_signature(ret, name, params)
            sigs.setdefault(name, (norm, hdr.name))
    return sigs


def check_abi_signatures() -> list[str]:
    """ABI.md prototypes for public SDK functions must match the headers."""
    abi = repo_path("compiler/ABI.md")
    if not abi.is_file():
        return []
    headers = _header_signatures()
    if not headers:
        return []

    drifts: list[str] = []
    text = abi.read_text(encoding="utf-8")
    for m in _C_PROTO_RE.finditer(_strip_c_comments(text)):
        name = m.group("name")
        if name not in headers:
            continue  # illustrative prototype, not a real SDK function
        ret = m.group("ret").strip()
        if ret in ("return", "if", "while", "for", "switch", "sizeof"):
            continue
        params = m.group("params")
        if not _is_typed_param_list(params):
            continue  # a call or non-declaration, not a prototype
        actual = _normalize_signature(ret, name, params)
        expected, src = headers[name]
        if actual != expected:
            # Line number of the match start in the original text.
            lineno = text.count("\n", 0, m.start()) + 1
            drifts.append(
                f"compiler/ABI.md:{lineno}: prototype for `{name}` is\n"
                f"      {actual}\n"
                f"    but {HEADER_DIR}/{src} declares\n"
                f"      {expected}\n"
                f"    — update the ABI.md worked example (signature, codegen "
                f"push list, and the stack-offset table) to match the header"
            )
    return drifts


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------


# --------------------------------------------------------------------------
# Check: SDK-shaped calls in the docs must exist, and deprecated names must
# not be taught as current (added 2026-09-26)
#
# check_phantom_api() above reads C code blocks of three files only. The
# 2026-09-26 audit found `colorMathSetMaskMain/Sub` in the colormath
# tutorial, `objRegisterTypes` in the object tutorial and PVSnesLib's
# `spcLoad/spcPlay` in the smconv page — all outside that list. This check
# reads every doc, prose and code alike, but only flags names that *look
# like SDK API*: a lower-case module prefix that at least two public
# functions share (`colorMath…`, `obj…`, `oam…`), or a retired PVSnesLib
# prefix. The user's own functions in snippets (`startGame`, `renderBoard`)
# are not flagged, nor is a name the same text defines.
#
# The second half flags a name the headers mark OPENSNES_DEPRECATED when a
# doc line cites it without saying so (no "deprecat", "renamed", "alias",
# "former", "old name", "pre-", "until", "used to"… on that line or the one
# before it, since prose wraps).
# --------------------------------------------------------------------------

_SDK_DOC_GLOBS = ["docs/**/*.md", "KNOWN_LIMITATIONS.md", "README.md",
                  "examples/README.md"]
# Pages whose job is to name other APIs (PVSnesLib's) or the names 1.0
# removes (UPGRADING.md) — exempt.
_SDK_DOC_EXEMPT = {"docs/MIGRATING_FROM_PVSNESLIB.md", "docs/UPGRADING.md"}
# Prefixes no current API uses but that a PVSnesLib habit brings back.
_RETIRED_PREFIXES = {"spc"}
# Module prefixes too generic to mean "SDK call" (a user writes setFoo too).
_GENERIC_PREFIXES = {"get", "set", "is", "on", "update", "player", "init"}
_CALL_RE = re.compile(r"\b([a-z]+)([A-Z]\w*)\s*\(")
_DEFINED_RE = re.compile(r"\b(?:void|u8|u16|s16|u32|s32|int|static|fixed|bool)\s+\**\s*(\w+)\s*\(")
_DEPRECATION_WORDS = re.compile(
    r"deprecat|renamed|alias|former|old name|pre-20|until 20|named .* until|was called|used to|existed|resolved",
    re.IGNORECASE)


def _sdk_doc_paths() -> list[Path]:
    root = repo_path()
    seen: dict[str, Path] = {}
    for pattern in _SDK_DOC_GLOBS:
        for p in sorted(root.glob(pattern)):
            rel = p.relative_to(root).as_posix()
            if "/build/" in rel or rel in _SDK_DOC_EXEMPT or not p.is_file():
                continue
            seen[rel] = p
    return [seen[k] for k in sorted(seen)]


def sdk_prefixes(api: set[str]) -> set[str]:
    """Module prefixes shared by at least two public camelCase functions."""
    counts: dict[str, int] = {}
    for name in api:
        m = re.match(r"^([a-z]+)[A-Z]", name)
        if m:
            counts[m.group(1)] = counts.get(m.group(1), 0) + 1
    return ({p for p, n in counts.items() if n >= 2} - _GENERIC_PREFIXES) | _RETIRED_PREFIXES


def sdk_phantoms_in_text(text: str, api: set[str], prefixes: set[str]) -> list[tuple[str, int]]:
    """Pure core (unit-testable): (name, line) of SDK-shaped calls not in `api`."""
    defined = set(_DEFINED_RE.findall(text))
    out: list[tuple[str, int]] = []
    seen: set[str] = set()
    for m in _CALL_RE.finditer(text):
        name = m.group(1) + m.group(2)
        if m.group(1) not in prefixes or name in api or name in defined or name in seen:
            continue
        seen.add(name)
        out.append((name, text.count("\n", 0, m.start()) + 1))
    return out


def deprecated_api_names() -> set[str]:
    names: set[str] = set()
    for hdr in sorted(repo_path("lib/include/snes").glob("*.h")):
        text = hdr.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r"OPENSNES_DEPRECATED\([^\n]*\)\s*\n[^(\n]*?\b(\w+)\s*\(", text):
            names.add(m.group(1))
    return names


def deprecated_citations_in_text(text: str, deprecated: set[str]) -> list[tuple[str, int]]:
    """Pure core: (name, line) where a deprecated name is cited as current."""
    out: list[tuple[str, int]] = []
    lines = text.splitlines()
    for lineno, line in enumerate(lines, 1):
        # Prose wraps: the word may sit on the line before the name.
        window = (lines[lineno - 2] + " " if lineno > 1 else "") + line
        if _DEPRECATION_WORDS.search(window):
            continue
        for name in deprecated:
            if re.search(r"`" + re.escape(name) + r"\b|\b" + re.escape(name) + r"\s*\(", line):
                out.append((name, lineno))
    return out


def check_sdk_names_in_docs() -> list[str]:
    api = _public_api_names()
    prefixes = sdk_prefixes(api)
    deprecated = deprecated_api_names()
    root = repo_path()
    drifts: list[str] = []
    for path in _sdk_doc_paths():
        rel = path.relative_to(root).as_posix()
        text = path.read_text(encoding="utf-8", errors="replace")
        for name, lineno in sdk_phantoms_in_text(text, api, prefixes):
            drifts.append(f"{rel}:{lineno}: `{name}(...)` looks like an SDK call but no "
                          f"header declares it (renamed? PVSnesLib name?)")
        for name, lineno in deprecated_citations_in_text(text, deprecated):
            drifts.append(f"{rel}:{lineno}: `{name}` is deprecated in lib/include/snes "
                          f"(OPENSNES_DEPRECATED) but cited as current — use the new "
                          f"name, or say on that line that it is deprecated")
    return drifts


# --------------------------------------------------------------------------
# Check: no retired tool in the agent / skill / hook definitions (2026-09-26)
#
# `.claude/agents/snes-engine-reviewer.md` was committed on 2026-09-23 telling
# every review to validate in Mesen2 and run `node run-all-tests.mjs` from the
# opensnes-emu submodule — both retired months earlier (luna is the only
# backend). Agents, skills and hooks are instructions: a stale one does not
# rot quietly like a note, it steers the next session wrong.
# --------------------------------------------------------------------------

_RETIRED_TOOLS_RE = re.compile(
    r"mesen|opensnes-emu|run-all-tests\.mjs|tests/run_tests\.sh|tests/mesen/",
    re.IGNORECASE)
# A line may name a retired tool to say it is retired.
_RETIRED_CONTEXT_RE = re.compile(
    r"retired|removed|no longer|replaced|obsolete|fausse|périm|stale|false",
    re.IGNORECASE)


def retired_tool_lines(text: str) -> list[int]:
    """Pure core: line numbers naming a retired tool as if current."""
    return [n for n, line in enumerate(text.splitlines(), 1)
            if _RETIRED_TOOLS_RE.search(line) and not _RETIRED_CONTEXT_RE.search(line)]


def check_no_retired_tools() -> list[str]:
    root = repo_path()
    drifts: list[str] = []
    # .github joined on 2026-10-08: the PR template still asked for a Mesen2
    # test and the bug report form suggested it, a year after the migration.
    for sub in (".claude/agents", ".claude/skills", ".claude/hooks", ".github"):
        base = repo_path(sub)
        if not base.is_dir():
            continue
        for path in sorted(p for p in base.rglob("*") if p.is_file()):
            text = path.read_text(encoding="utf-8", errors="replace")
            for lineno in retired_tool_lines(text):
                drifts.append(f"{path.relative_to(root).as_posix()}:{lineno}: names a "
                              f"retired tool (Mesen2 / opensnes-emu / tests/*.sh) — "
                              f"luna is the only backend (.claude/rules/luna_tooling.md)")
    return drifts


# --------------------------------------------------------------------------
# Check: every example README names the modules its Makefile links
# (2026-09-26)
#
# `.claude/rules/new_example.md` asks for a "Modules Used" section; the docs
# audit found 33 READMEs without one and 26 that omitted modules their
# Makefile declares (gameloop, anim, math…). The check reads LIB_MODULES
# (`:=`/`?=`/`+=`) and accepts any format in the section — table, list,
# backticks or not — as long as each declared module name appears in it.
# --------------------------------------------------------------------------

_MODULES_HEADING_RE = re.compile(r"^(#{2,3}) Modules[^\n]*\n(.*?)(?=^#{1,3} |\Z)", re.M | re.S)


def declared_lib_modules(makefile_text: str) -> list[str]:
    mods: list[str] = []
    for m in re.finditer(r"^LIB_MODULES\s*[:?+]?=\s*([^#\n]*)", makefile_text, re.M):
        for tok in m.group(1).split():
            if tok not in mods:
                mods.append(tok)
    return mods


def modules_missing_from_readme(readme_text: str, declared: list[str]) -> list[str] | None:
    """None when the README has no Modules section; else the declared
    modules the section does not name."""
    m = _MODULES_HEADING_RE.search(readme_text)
    if not m:
        return None
    words = set(re.findall(r"[a-z0-9_]+", m.group(2)))
    return [mod for mod in declared if mod not in words]


_PAR_MODULES_RE = re.compile(r"@par Modules Used(.*?)(?=@par |@see|\*/)", re.S)


def modules_missing_from_par(main_text: str, declared: list[str]) -> list[str] | None:
    """None when main.c has no `@par Modules Used`; else the declared modules
    the paragraph does not name."""
    m = _PAR_MODULES_RE.search(main_text)
    if not m:
        return None
    words = set(re.findall(r"[a-z0-9_]+", m.group(1)))
    return [mod for mod in declared if mod not in words]


def check_example_modules() -> list[str]:
    root = repo_path()
    drifts: list[str] = []
    # main.c's `@par Modules Used` too (2026-10-15): eleven omitted a module
    # their Makefile links, which the README check could not see
    for mk in sorted(repo_path("examples").glob("*/*/Makefile")):
        main = mk.parent / "main.c"
        declared = declared_lib_modules(mk.read_text(encoding="utf-8"))
        if not declared or not main.is_file():
            continue
        missing = modules_missing_from_par(main.read_text(encoding="utf-8"), declared)
        if missing:
            drifts.append(f"{main.relative_to(root).as_posix()}: '@par Modules Used' omits "
                          f"{', '.join(missing)}, which the Makefile links")
    for mk in sorted(repo_path("examples").glob("*/*/Makefile")):
        readme = mk.parent / "README.md"
        if not readme.is_file():
            continue
        declared = declared_lib_modules(mk.read_text(encoding="utf-8"))
        if not declared:
            continue
        rel = readme.relative_to(root).as_posix()
        missing = modules_missing_from_readme(readme.read_text(encoding="utf-8"), declared)
        if missing is None:
            drifts.append(f"{rel}: no 'Modules Used' section (the Makefile links "
                          f"{', '.join(declared)}) — see .claude/rules/new_example.md")
        elif missing:
            drifts.append(f"{rel}: 'Modules Used' omits {', '.join(missing)}, "
                          f"which the Makefile links")
    return drifts


# Anchor 12: every `?=` variable of make/common.mk is on the knobs page.
# A knob only the Makefile knows about is one no user can find (audit
# 2026-09-26: eight of them, USE_FASTROM among them, named in no page).
_KNOB_RE = re.compile(r"^([A-Z_][A-Z0-9_]*)\s*\?=", re.M)
BUILD_KNOBS_PAGE = "docs/tools/build.md"


def makefile_knobs(mk_text: str) -> list[str]:
    """The `?=` variables of a Makefile, in order of first appearance."""
    seen: list[str] = []
    for name in _KNOB_RE.findall(mk_text):
        if name not in seen:
            seen.append(name)
    return seen


def knobs_missing(knobs: list[str], page_text: str) -> list[str]:
    """Knobs not named as `NAME` (backticked) on the page."""
    return [k for k in knobs if f"`{k}`" not in page_text]


def check_build_knobs() -> list[str]:
    page = repo_path(BUILD_KNOBS_PAGE)
    if not page.is_file():
        return [f"{BUILD_KNOBS_PAGE} is missing (the Makefile knobs reference)"]
    knobs = makefile_knobs(repo_path("make/common.mk").read_text(encoding="utf-8"))
    missing = knobs_missing(knobs, page.read_text(encoding="utf-8"))
    return [f"{BUILD_KNOBS_PAGE}: make/common.mk reads `{k} ?= ...` but the page "
            f"does not name `{k}`" for k in missing]


# --- anchor 13: the benchmark table of docs/BENCHMARK.md --------------------
# The page prints, for each benchmark function, PVSnesLib's two figures and
# ours, a TOTAL row and a percentage that the summary table repeats. Ours come
# from devtools/cyclecount/bench_baseline.json (the file `make bench` gates
# on). Caught as the page saying -32.2 % for four months after far pointers
# had made it -20.4 % (review of 2026-09-26, action 9).
BENCH_PAGE = "docs/BENCHMARK.md"
BENCH_BASELINE = "devtools/cyclecount/bench_baseline.json"
BENCH_ROW_RE = re.compile(
    r"^\s+([a-z_0-9]+|TOTAL)\s+(\d+)\s+(\d+)\s+(\d+)\s+([+-]\d+\.\d)%\s*$", re.M)
BENCH_SUMMARY_RE = re.compile(
    r"\*\*[−-](\d+\.\d)\s*%\*\*\s+vs PVSnesLib \+ 816-opt \((\d+) vs (\d+) cycles\)")


def bench_table_drifts(page: str, baseline: dict[str, int]) -> list[str]:
    """Drifts between the page's table and the measured baseline."""
    rows = BENCH_ROW_RE.findall(page)
    if not rows:
        return [f"{BENCH_PAGE}: no benchmark table found (the row format changed?)"]
    out: list[str] = []
    ours_sum = opt_sum = 0
    total = None
    for name, _plain, opt, ours, pct in rows:
        if name == "TOTAL":
            total = (int(opt), int(ours), pct)
            continue
        ours_sum += int(ours)
        opt_sum += int(opt)
        if name not in baseline:
            out.append(f"{BENCH_PAGE}: row `{name}` is not in {BENCH_BASELINE}")
        elif baseline[name] != int(ours):
            out.append(f"{BENCH_PAGE}: `{name}` says {ours} cycles, "
                       f"{BENCH_BASELINE} measures {baseline[name]}")
    if total is None:
        return out + [f"{BENCH_PAGE}: the table has no TOTAL row"]
    opt_total, ours_total, pct = total
    if (opt_total, ours_total) != (opt_sum, ours_sum):
        out.append(f"{BENCH_PAGE}: TOTAL says {opt_total} / {ours_total}, "
                   f"its rows add up to {opt_sum} / {ours_sum}")
    want = f"{100.0 * (ours_sum - opt_sum) / opt_sum:+.1f}"
    if pct != want:
        out.append(f"{BENCH_PAGE}: TOTAL says {pct}%, the rows give {want}%")
    m = BENCH_SUMMARY_RE.search(page)
    if not m:
        out.append(f"{BENCH_PAGE}: the summary line (\"**−N %** vs PVSnesLib + "
                   f"816-opt (A vs B cycles)\") was not found")
    elif (m.group(1), int(m.group(2)), int(m.group(3))) != (want.lstrip("+-"), ours_sum, opt_sum):
        out.append(f"{BENCH_PAGE}: the summary says −{m.group(1)} % "
                   f"({m.group(2)} vs {m.group(3)}), the table gives "
                   f"{want}% ({ours_sum} vs {opt_sum})")
    return out


# --------------------------------------------------------------------------
# Check 15: the header -> tutorial map of docs/API_INDEX.md (added 2026-10-05,
# docs audit rec 8; the map lived in docs/README.md until lot 6 of the docs
# plan, 2026-10-14). The page said the table was "generated"; nothing checked
# it. Every public header must have a row, every header a row names must
# exist, and every tutorial a row links must exist.
# --------------------------------------------------------------------------

HEADER_MAP_DOC = "docs/API_INDEX.md"
HEADER_MAP_HEADING = "## Header → tutorial map"


# --------------------------------------------------------------------------
# Check 16: no page, example or template cites a name removed from the SDK
# (added 2026-10-05, lot B/G of the 1.0 plan). The list is
# make/removed_api.txt; docs/UPGRADING.md and MIGRATING_FROM_PVSNESLIB.md
# exist to name them and are exempt, CHANGELOG.md is history.
# --------------------------------------------------------------------------

_REMOVED_SCAN_GLOBS = ["docs/**/*.md", "examples/**/*.c", "examples/**/*.h",
                       "examples/**/*.asm", "examples/**/*.md", "templates/*",
                       "lib/include/snes/*.h", "lib/source/*", "KNOWN_LIMITATIONS.md",
                       "README.md", "testing/manifests/*.toml"]
_REMOVED_EXEMPT = {"docs/UPGRADING.md", "docs/MIGRATING_FROM_PVSNESLIB.md"}


def removed_api_names() -> dict[str, str]:
    path = repo_path("make/removed_api.txt")
    names: dict[str, str] = {}
    if path.is_file():
        for line in path.read_text(encoding="utf-8").splitlines():
            if line and not line.startswith("#"):
                parts = line.split("\t")
                names[parts[0]] = parts[1] if len(parts) > 1 else ""
    return names


# Anchor 17 (2026-10-06): nothing a user project's build executes is an
# interpreted script (.claude/rules/two_audiences.md, rule 1). make/common.mk
# had ten python3 calls on 2026-10-05; the last one left the next day. A
# recipe or variable line that names an interpreter fails here; comments may
# tell the history. The release recipe must not copy a devtools script
# either: the zip is what the game developer gets.
INTERPRETER_RE = re.compile(r"\b(python3?|perl|ruby|node|uv run)\b")


def check_user_build_has_no_interpreter() -> list[str]:
    drifts: list[str] = []
    for n, line in enumerate(repo_path("make/common.mk").read_text(encoding="utf-8").splitlines(), 1):
        stripped = line.strip()
        if stripped.startswith("#") or stripped.startswith("@#"):
            continue
        m = INTERPRETER_RE.search(line)
        if m:
            drifts.append(f"make/common.mk:{n}: a user build calls `{m.group(1)}` — every step is a binary "
                          f"of bin/ or the shell CLI (.claude/rules/two_audiences.md, rule 1)")
    makefile = repo_path("Makefile").read_text(encoding="utf-8")
    start = makefile.find("\nrelease:")
    end = makefile.find("\nrelease-", start + 1)
    recipe = makefile[start:end if end > start else len(makefile)]
    for n, line in enumerate(recipe.splitlines()):
        if line.strip().startswith("@#"):
            continue
        if re.search(r"devtools/|\.py\b", line):
            drifts.append(f"Makefile, release recipe: `{line.strip()[:80]}` puts a contributor script in the zip "
                          f"(.claude/rules/two_audiences.md, rule 3)")
    return drifts


def check_removed_api_names() -> list[str]:
    names = removed_api_names()
    if not names:
        return []
    rx = re.compile(r"\b(" + "|".join(re.escape(n) for n in names) + r")\b")
    drifts: list[str] = []
    seen: set[Path] = set()
    for g in _REMOVED_SCAN_GLOBS:
        for path in sorted(repo_path().glob(g)):
            if not path.is_file() or path in seen:
                continue
            seen.add(path)
            rel = path.relative_to(repo_path()).as_posix()
            if rel in _REMOVED_EXEMPT or "/build/" in rel:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            for lineno, line in enumerate(text.splitlines(), 1):
                for m in rx.finditer(line):
                    low = line.lower()
                    if "removed" in low or "retir" in low:
                        continue        # the line says it is gone
                    drifts.append(f"{rel}:{lineno}: `{m.group(1)}` was removed from the SDK "
                                  f"(make/removed_api.txt: use {names[m.group(1)]}); "
                                  f"a page or example must not teach it")
    return drifts


# Anchor 18 (2026-10-14): user pages describe the present. A dated history
# phrase ("until 2026-10-05 it did X", "fixed 2026-09-18", "since
# 2026-05-09") and a link into the maintainer notes (.claude/) belong in the
# CHANGELOG and the notes, not in a page a game developer reads. The
# documentation review of that day took 600 such lines out.
_HISTORY_SCAN_GLOBS = ["docs/**/*.md", "README.md", "KNOWN_LIMITATIONS.md",
                       "PHILOSOPHY.md", "ROADMAP.md", "examples/README.md",
                       # the examples are user pages too (2026-10-15)
                       "examples/*/README.md", "examples/*/*/README.md", "examples/*/*/main.c"]
_HISTORY_EXEMPT = {"docs/UPGRADING.md", "docs/MIGRATING_FROM_PVSNESLIB.md",
                   "docs/tools/luna.md"}
_HISTORY_RX = re.compile(r"\b(?:[Uu]ntil|[Ss]ince|[Ff]ixed(?: on)?|[Rr]esolved)\s+20\d\d-\d\d")
_NOTES_RX = re.compile(r"\.claude/")


def check_no_history_in_user_docs() -> list[str]:
    drifts: list[str] = []
    seen: set[Path] = set()
    for g in _HISTORY_SCAN_GLOBS:
        for path in sorted(repo_path().glob(g)):
            if not path.is_file() or path in seen:
                continue
            seen.add(path)
            rel = path.relative_to(repo_path()).as_posix()
            if rel in _HISTORY_EXEMPT or "/build/" in rel or "doxygen-awesome" in rel:
                continue
            for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                m = _HISTORY_RX.search(line)
                if m:
                    drifts.append(f"{rel}:{lineno}: `{m.group(0)}…` is history; a user page says how "
                                  f"things are now (the CHANGELOG keeps what changed when)")
                if _NOTES_RX.search(line):
                    drifts.append(f"{rel}:{lineno}: a user page points into `.claude/` (maintainer "
                                  f"notes); cite a user document or nothing")
    return drifts


# Anchor 19 (2026-10-15): a file an example's comment names exists. Twenty-six
# examples said a symbol was "defined in data.asm" in a folder with no
# data.asm: the assets had moved to settings files and the comments stayed.
_NAMED_FILE_RX = re.compile(r"\b(?:(?:defined|declared|generated|lives?|loaded|included) (?:in|from|by)"
                            r"|(?:from|in)) "
                            r"`?((?:[\w-]+/)*[\w-]+\.(?:asm|s|inc|bin|c|h|as|pic|pal|map))\b")
_GENERATED_EXT = (".pic", ".pal", ".map", ".inc", ".as", ".bin", ".h", ".cmap", ".brr")


def named_file_missing(example: Path, name: str) -> bool:
    """Whether a file named by a comment of `example` is absent: not in the
    folder (or res/), and not an output of a settings file there."""
    for base in (example, example / "res"):
        if (base / name).is_file() or (base / Path(name).name).is_file():
            return False
    for sdk in ("templates", "lib/include", "lib/include/snes", "lib/source"):
        if (repo_path(sdk) / name).is_file():
            return False                # a file of the SDK
    if name.endswith(_GENERATED_EXT):
        stem = Path(name).name.split(".")[0].split("_")[0]
        for base in (example, example / "res"):
            if any(base.glob(f"{stem}*.toml")):
                return False
    return True


def check_named_files() -> list[str]:
    drifts: list[str] = []
    for main in sorted(repo_path("examples").glob("*/*/main.c")):
        ex = main.parent
        for path in sorted(p for p in ex.iterdir() if p.suffix in (".c", ".h") and _git_tracked(p)):
            for lineno, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                for m in _NAMED_FILE_RX.finditer(line):
                    if named_file_missing(ex, m.group(1)):
                        drifts.append(f"{path.relative_to(repo_path()).as_posix()}:{lineno}: names "
                                      f"`{m.group(1)}`, which is not in the example and no settings "
                                      f"file there produces it")
    return drifts


# Anchor 5, second half (2026-10-15): every example is cited by the learning
# path or by its category README. Thirty-one examples were on neither path
# (blocks among them) and eighteen missing from their category's table.
LEARNING_PATH_DOC = "docs/LEARNING_PATH.md"


def example_citation_gaps(examples: list[str], path_text: str, readmes: dict) -> list[str]:
    """The examples (`cat/name`) the learning path does not name
    (`examples_cat_name`) and their category README does not link
    (`](name/)`)."""
    gaps = []
    for ex in examples:
        cat, name = ex.split("/")
        in_path = re.search(rf"\bexamples_{cat}_{name}\b", path_text) is not None
        in_readme = f"]({name}/)" in readmes.get(cat, "")
        if not in_path or not in_readme:
            gaps.append(ex + (" (learning path)" if not in_path else "")
                        + (" (its category README)" if not in_readme else ""))
    return gaps


def check_examples_cited() -> list[str]:
    root = repo_path("examples")
    path = repo_path(LEARNING_PATH_DOC)
    if not root.is_dir() or not path.is_file():
        return []
    examples = sorted(m.parent.relative_to(root).as_posix() for m in root.glob("*/*/main.c"))
    readmes = {c.name: (c / "README.md").read_text(encoding="utf-8")
               for c in root.iterdir() if (c / "README.md").is_file()}
    return [f"examples/{g.split(' ')[0]}: not cited by"
            f"{g[len(g.split(' ')[0]):]} — every example is on the learning path "
            f"and in its category's table" for g in
            example_citation_gaps(examples, path.read_text(encoding="utf-8"), readmes)]


def check_header_map() -> list[str]:
    drifts: list[str] = []
    doc = repo_path(HEADER_MAP_DOC)
    inc = repo_path("lib/include/snes")
    if not doc.is_file() or not inc.is_dir():
        return drifts
    text = doc.read_text(encoding="utf-8")
    if HEADER_MAP_HEADING not in text:
        return [f"{HEADER_MAP_DOC}: the '{HEADER_MAP_HEADING}' section is gone — "
                f"the sentinel (anchor 15) checks it; restore it or retire the check"]
    section = text[text.index(HEADER_MAP_HEADING):]
    nxt = section.find("\n## ", len(HEADER_MAP_HEADING))
    if nxt != -1:
        section = section[:nxt]
    rows = [l for l in section.splitlines() if l.startswith("| `")]
    named: set[str] = set()
    for line in rows:
        lineno = text.count("\n", 0, text.index(line)) + 1
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        for h in re.findall(r"`([a-z0-9_]+\.h)`", cells[0]):
            named.add(h)
            if not (inc / h).is_file():
                drifts.append(f"{HEADER_MAP_DOC}:{lineno}: the header map names "
                              f"`{h}`, which is not in lib/include/snes/")
        for link in re.findall(r"\]\(([^)#]+)\)", cells[1] if len(cells) > 1 else ""):
            if not (doc.parent / link).is_file():
                drifts.append(f"{HEADER_MAP_DOC}:{lineno}: the header map links "
                              f"`{link}`, which does not exist")
    for h in sorted(p.name for p in inc.glob("*.h")):
        if h not in named:
            drifts.append(f"{HEADER_MAP_DOC}: public header `{h}` has no row in the "
                          f"header → tutorial map")
    return drifts


def check_benchmark_table() -> list[str]:
    import json
    page, base = repo_path(BENCH_PAGE), repo_path(BENCH_BASELINE)
    if not page.is_file() or not base.is_file():
        return [f"{BENCH_PAGE} or {BENCH_BASELINE} is missing"]
    return bench_table_drifts(page.read_text(encoding="utf-8"),
                              json.loads(base.read_text(encoding="utf-8")))


# --- anchor 22: the measured-workloads headline matches its table -----------
# docs/BENCHMARK.md prints a generated table of the luna workloads whose Total
# row gives the master-cycle saving (-63.4 %); the page's opening and the
# ROADMAP repeat it in prose ("62 % (below)"). Anchor 13 reads the static
# table and the summary line, not this headline: the prose said 62 % for the
# day after the table said -63.4 % (an independent review, 2026-11-09).
SDKBENCH_TOTAL_RE = re.compile(r"^\|\s*\*\*Total\*\*[^\n]*?\*\*[−-](\d+(?:\.\d)?)\s*%\*\*", re.M)
SDKBENCH_CLAIMS = (
    re.compile(r"measured on (\d+) whole workloads, (\d+) %"),            # BENCHMARK.md opening
    re.compile(r"(\d+) % faster measured on luna on (\d+) workloads"),     # ROADMAP.md status
)


def sdkbench_headline_drifts(page: str, prose: dict[str, str]) -> list[str]:
    """Headline claims of `prose` (path -> text) against the table's Total row of `page`."""
    m = SDKBENCH_TOTAL_RE.search(page)
    if not m:
        return [f"{BENCH_PAGE}: the measured-workloads table has no Total row (the format changed?)"]
    want = round(float(m.group(1)))
    out: list[str] = []
    found = 0
    for path, text in prose.items():
        flat = " ".join(text.split())
        for rx in SDKBENCH_CLAIMS:
            for hit in rx.finditer(flat):
                found += 1
                # the two spellings put the percentage first or second
                pct = int(hit.group(2)) if "whole workloads" in hit.group(0) else int(hit.group(1))
                if pct != want:
                    out.append(f"{path}: says {pct} % for the measured workloads, "
                               f"the Total row of {BENCH_PAGE} gives {m.group(1)} % (= {want})")
    if not found:
        out.append("no headline of the measured workloads found in the docs (the wording changed?)")
    return out


def check_sdkbench_headline() -> list[str]:
    page = repo_path(BENCH_PAGE)
    if not page.is_file():
        return [f"{BENCH_PAGE} is missing"]
    text = page.read_text(encoding="utf-8")
    prose = {BENCH_PAGE: text}
    road = repo_path("ROADMAP.md")
    if road.is_file():
        prose["ROADMAP.md"] = road.read_text(encoding="utf-8")
    return sdkbench_headline_drifts(text, prose)


# Anchor 23 (2026-12-01): the maintainer's notes are not published. They live
# in a private repository linked at .claude/notes (memory_routing.md): no
# file under it is tracked here, and no public file outside .claude/ cites
# one, since a clone does not have it.
_NOTE_CITED_RX = re.compile(r"\.claude/notes/[A-Za-z0-9_]")
_NOTE_CITED_EXEMPT = {"devtools/test_check_doc_drift.py"}


def notes_drifts(files: dict[str, str]) -> list[str]:
    """`files`: tracked path -> its text."""
    drifts: list[str] = []
    for rel, text in sorted(files.items()):
        if rel == ".claude/notes" or rel.startswith(".claude/notes/"):
            drifts.append(f"{rel}: tracked here; a note belongs to the private notes repository "
                          f"(`git rm --cached`)")
            continue
        if rel.startswith(".claude/") or rel in _NOTE_CITED_EXEMPT:
            continue
        for lineno, line in enumerate(text.splitlines(), 1):
            if _NOTE_CITED_RX.search(line):
                drifts.append(f"{rel}:{lineno}: cites a note a clone does not have; say what the "
                              f"reader needs here, or drop the citation")
    return drifts


def check_notes_stay_private() -> list[str]:
    listed = subprocess.run(["git", "-C", str(repo_path()), "ls-files", "-z"],
                            capture_output=True, text=True)
    if listed.returncode != 0 or not listed.stdout:
        return [f"anchor 23: `git ls-files` gave nothing: {listed.stderr.strip()}"]
    files: dict[str, str] = {}
    for rel in filter(None, listed.stdout.split("\0")):
        path = repo_path(rel)
        if path.is_file():              # a submodule is a directory
            files[rel] = path.read_text(encoding="utf-8", errors="ignore")
        elif rel.startswith(".claude/notes"):
            files[rel] = ""
    return notes_drifts(files)


def run_checks(quiet: bool) -> int:
    canonical_ver, canonical_date = canonical_version()
    canonical_n = canonical_examples_count()

    if not quiet:
        print(f"canonical version : {canonical_ver} ({canonical_date})")
        print(f"canonical examples: {canonical_n}")
        print()

    all_drifts: list[str] = []
    all_drifts.extend(check_snes_h_version(canonical_ver))
    all_drifts.extend(check_roadmap_status(canonical_ver))
    all_drifts.extend(check_landing_version(canonical_ver))
    all_drifts.extend(check_examples_count(canonical_n))
    all_drifts.extend(check_phantom_api())
    all_drifts.extend(check_abi_signatures())
    all_drifts.extend(check_example_paths())
    all_drifts.extend(check_category_sums(canonical_n))
    all_drifts.extend(check_roadmap_footer_date(canonical_date))
    all_drifts.extend(check_asm_bank_comments())
    all_drifts.extend(check_example_stale_claims())
    all_drifts.extend(check_oam_hdma_claims())
    all_drifts.extend(check_screenshot_basenames())
    all_drifts.extend(check_sdk_names_in_docs())
    all_drifts.extend(check_no_retired_tools())
    all_drifts.extend(check_example_modules())
    all_drifts.extend(check_build_knobs())
    all_drifts.extend(check_benchmark_table())
    all_drifts.extend(check_sdkbench_headline())
    all_drifts.extend(check_header_map())
    all_drifts.extend(check_removed_api_names())
    all_drifts.extend(check_user_build_has_no_interpreter())
    all_drifts.extend(check_no_history_in_user_docs())
    all_drifts.extend(check_named_files())
    all_drifts.extend(check_examples_cited())
    all_drifts.extend(check_notes_stay_private())

    if all_drifts:
        print("DRIFT DETECTED:", file=sys.stderr)
        for d in all_drifts:
            print(f"  - {d}", file=sys.stderr)
        print(
            f"\nFix the items above and rerun `make lint-docs`. See "
            f"`.claude/rules/doc_consistency.md` for the full policy.",
            file=sys.stderr,
        )
        return 1

    if not quiet:
        print("OK: no doc drift detected.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="OpenSNES doc-drift sentinel — see .claude/rules/doc_consistency.md",
    )
    parser.add_argument("--quiet", action="store_true",
                        help="suppress non-error output")
    args = parser.parse_args()
    try:
        return run_checks(args.quiet)
    except FileNotFoundError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
