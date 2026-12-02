---
paths:
  - "docs/**"
  - "*.md"
  - "lib/include/**"
---

# Doc Consistency Rules (Auto-loaded)

CRITICAL: Three classes of doc/code drift have caused hard-to-trace problems
in this project's history. They are now mechanically blocked by
`devtools/check_doc_drift.py`, which is wired into `make lint-docs` and the
`doc-drift` job in `.github/workflows/lint.yml`. Read this file before
touching any doc that names a version, an examples count, or the framework
opt-in list.

## What the sentinel watches

1. **`lib/include/snes.h` version macros** must match the head version in
   `CHANGELOG.md`. Ship-blocker: a public macro that lies. Caught
   historically as `OPENSNES_VERSION_STRING "0.1.0-dev"` while the project
   was at v0.16.0 — every release shipped wrong macros for months.

2. **`ROADMAP.md` "Current Status: post-vX.Y.Z" line** must match the
   `CHANGELOG.md` head. Caught historically as ROADMAP saying
   "post-v0.13.0 (developing toward v0.14.0)" while the project was at
   v0.16.0 — three minor versions stale.

3. **Examples count claims in active docs** (`ROADMAP.md`, `README.md`,
   `.claude/rules/*.md`, and since 2026-09-26 the `Makefile`, the
   workflows and `testing/README.md`) must match
   `find examples -name 'main.c' | wc -l`.
   Caught historically as the pre-v0.16.0 count (one off the current
   total) sticking around in `testing.md` and `nmi_audit.md` after
   v0.16.0 shipped the new `scene_stack` example. `CHANGELOG.md` is
   exempt — historical entries freeze a past state on purpose.

4. **ABI prototypes quoted in `compiler/ABI.md`** must match the canonical
   declaration in `lib/include/snes/*.h`. `ABI.md` is the canonical ABI
   reference; a stale prototype there silently invalidates its whole
   stack-offset table. Caught historically as the `oamSet` worked example
   pinning a 6-arg `(u8 id, u16 x, u16 y, u16 attr, u8 size, u16 tile)`
   signature while the real API is 7-arg `(u16 id, u16 x, u16 y, u16 tile,
   u16 palette, u16 priority, u16 flags)` — every offset in the table was
   wrong. Only prototypes whose function name exists in a header are
   checked; illustrative prototypes and code-block *calls* are ignored.

5. **Example paths quoted in onboarding docs** (`ROADMAP.md`,
   `examples/README.md`, `docs/GETTING_STARTED.md`) must exist under
   `examples/`. Caught historically as GETTING_STARTED sending newcomers
   to `memory/superfx_3d` (real home: `graphics/effects/superfx_3d`) and
   ROADMAP listing a `sa1_speed` example that never existed.
   Since 2026-10-15 the other way round too: every example is named by
   `docs/LEARNING_PATH.md` and linked by its category README — thirty-one
   examples were on no path (blocks among them).

6. **Per-category counts in `examples/README.md`'s table** must match the
   per-directory `main.c` count, and their sum the corpus total. Caught
   historically as the table summing to 53 under a "56 examples" header.

7. **`ROADMAP.md` footer date** (`*Last updated: YYYY-MM-DD`) must not
   predate the head release date in `CHANGELOG.md`. Caught historically
   as a 2026-05-07 footer under a post-v0.26.0 (2026-07-02) status line.

8. **No pre-A6 bank-assumption prose in `lib/source/*.asm`** — comments
   claiming "assumes … bank $00" or "only passes 16-bit pointers"
   describe the pre-A6 ABI; post-A6 the bank is read from the far
   pointer's bank byte. Caught historically as dma.asm's "BANK
   LIMITATION" header contradicting its own per-function stack maps —
   prose the ABI lint (which only reads `lda N,s` annotations) can't see.

9. **Example READMEs name the modules their Makefile links** (since
   2026-09-26): each `examples/*/*/README.md` has a "Modules" section in
   which every `LIB_MODULES` name of the Makefile appears (any format).
   Caught as 33 READMEs without the section and 5 omitting `gameloop`,
   `math` or `fixed32`.

10. **Docs cite only functions that exist, and deprecated ones as
    deprecated** (since 2026-09-26): an SDK-shaped call no header declares,
    or an `OPENSNES_DEPRECATED` name cited without saying so on that line or
    the one before, fails. Caught as `colorMathSetMaskMain/Sub`,
    `objRegisterTypes`, `spcLoad/spcPlay`, `mosaicEnable` in API_INDEX.

11. **No retired tool in `.claude/agents`, `skills`, `hooks`** (since
    2026-09-26), **nor in `.github`** (since 2026-10-08): Mesen2,
    opensnes-emu, `tests/*.sh` — caught as the snes-engine-reviewer agent
    committed with all three, then as the PR template and the bug report
    form still asking for a Mesen2 test.

12. **Every `?=` variable of `make/common.mk` is on `docs/tools/build.md`**
    (since 2026-09-26), backticked. Caught as eight knobs named in no page
    (`USE_FASTROM`, `ROMSIZE`, `SPCSRC`, the three thresholds…) and one,
    `BPP`, that nothing read.

13. **The benchmark table of `docs/BENCHMARK.md`** (since 2026-10-03): each
    row's OpenSNES figure must equal `devtools/cyclecount/bench_baseline.json`,
    the TOTAL row must be the sum of its rows, and the percentage and the
    summary line must follow. Caught as the page saying −32.2 % for four
    months after far pointers had made it −20.4 %. After an intentional
    codegen change: `make bench` to see the new figures, update the baseline
    and the page in the same commit.

14. **No example teaches a fixed or imaginary bug** (since 2026-10-04): a
    short motif list over `examples/**/*.{c,h,md}` — `framesize=158`, "uses
    logical shift", "assumes bank $00", "spill to bank 1", "must be in bank
    $00 WRAM", "due to a compiler quirk". Caught as six comments and README lines
    (shmup_1942, superscope, window, parallax_scroll, two_players) still
    teaching the pre-A6 bank constraint, a logical shift the compiler never
    did, a string spill that #127.3 ended, and a stale cost figure
    (examples audit, F_examples.md PF4). Explain history in other words.

15. **The header → tutorial map of `docs/API_INDEX.md`** (since 2026-10-05;
    in `docs/README.md` until 2026-10-14): every public header of
    `lib/include/snes/` has a row, and every header and tutorial a row names
    exists. The page called the table "generated"
    while nothing produced or checked it (docs audit, E_docs.md rec 8).
    `CLAUDE.md` joined the files whose example count is checked (anchor 3).

16. **No removed name is taught** (since 2026-10-05, lots B/G of the 1.0
    plan): every name of `make/removed_api.txt` is absent from `docs/`,
    the examples, the templates, the headers and the manifests, unless the
    line says it is removed; `UPGRADING.md` and the PVSnesLib migration
    guide are exempt. The list grows with each removal lot and is also what
    `opensnes upgrade` reports to a project written against 0.x.

17. **No interpreter in a user build** (since 2026-10-06): no recipe or
    variable line of `make/common.mk` names `python`, `perl`, `ruby`,
    `node` or `uv run`, and the `release` recipe of the `Makefile` copies
    nothing from `devtools/` and no `.py`. `common.mk` had ten `python3`
    calls on the morning of 2026-10-05; the last one (the 0.x-name hint)
    became `opensnes upgrade`, in the CLI (compiled the same day), the next day
    (`.claude/rules/two_audiences.md`, rule 1). Comments may tell the
    history; a call may not come back.

18. **User pages describe the present** (since 2026-10-14): in `docs/`,
    `README.md`, `KNOWN_LIMITATIONS.md`, `PHILOSOPHY.md`, `ROADMAP.md` and
    `examples/README.md`, no dated history phrase (`until / since / fixed /
    resolved 20YY-MM`) and no link into `.claude/`. The documentation review
    of that day took about 600 lines of history out of the user pages
    (KNOWN_LIMITATIONS 866 → 425 lines, ROADMAP 360 → 76): fixed bugs are the
    CHANGELOG's, maintainer notes are the maintainers'. `UPGRADING.md`, the
    PVSnesLib migration guide and the generated `tools/luna.md` are exempt.
    Since 2026-10-15 the examples are user pages too: their `README.md` and
    `main.c` are read by this anchor.

19. **A file an example's comment names exists** (since 2026-10-15): "defined
    in data.asm", "from data.asm", "lives in res/x.bin" — the file is in the
    example's folder, is an output of a settings file there, or is a file of
    the SDK. Caught as twenty-six comments naming a data.asm their folder no
    longer had (the assets had moved to settings files) — examples review
    before 1.0, which also extended anchor 9 to `main.c`'s `@par Modules
    Used` and anchor 14 to the examples' `.asm` and Makefiles, with the
    motifs "refreshed every scanline", "bank-$00-hardcoded", "right-to-left
    push", "CANNOT be read from C", the retired converters' names and smconv
    run by hand.

20. **The site's front page shows the release** (since 2026-10-18):
    every `>vX.Y.Z` chip of `docs/landing/index.html` must equal the
    `CHANGELOG.md` head, like the version macros (anchor 1). Caught as the
    page saying v0.35.0, 83 examples and seven retired converters fifteen
    releases later; anchor 3 reads its example counts (and the starter's
    README) since the same day.

21. **OAM address and HDMA count byte are taught right** (since 2026-11-05):
    no `OAMADD… = x * 4` in `docs/`, `lib/` or the examples (OAMADD is a word
    address: sprite N = `N * 2`), and no "bit 7 = repeat mode, bits 0-6 = count"
    (`$01-$80` no repeat, 1-128 lines; `$81-$FF` repeat, 1-127). Caught by
    rag-partner when it built an evaluation set from our hardware docs.

22. **The measured-workloads headline matches its table** (since 2026-11-09):
    "N % (below)" in the opening of `docs/BENCHMARK.md` and "N % faster measured
    on luna on 23 workloads" in `ROADMAP.md` must equal the rounded master-cycle
    saving of the generated table's Total row. Caught as the prose saying 62 % over
    a table that said -63.4 % (an independent review of 2026-11-09); anchor 13 only reads the
    static table and its summary line.

23. **The maintainer's notes are not published** (since 2026-12-01, owner
    decision): no file under `.claude/notes/` is tracked, and no file outside
    `.claude/` cites one (`.claude/notes/<anything>`): the notes live in a
    private repository (`memory_routing.md`) and a clone does not have them.

Count claims (anchor 3) are matched on a **soft-wrapped** view of each doc
(single newlines count as spaces), so a claim split across two lines —
ROADMAP's historical `54\nworking examples` — can no longer hide, and the
`### Examples (N)` / `(N / N)` forms are matched too.

## Mandatory workflow

Before committing any change that touches one of those classes:

```sh
make lint-docs
```

It exits 0 on green, 1 on drift with an actionable message per finding.

## Doc-render convention: never put an inline `code` span inside `"..."`

Doxygen's Markdown parser mangles an inline code span placed inside an ASCII
double-quoted phrase — it leaks into the page as a literal `<tt>…</tt>` tag (when
the line wraps) or as raw backticks (single line). So write the citation **or**
the code, not code-inside-a-quote:

- ✅ `the principle: compute the` `` `left` `` `and` `` `right` `` `edge …`
- ✅ `PHILOSOPHY.md calls out "no printf in core lib"`  (quote, no backticks)
- ❌ `"read from bank` `` `$00` `` `"`  ·  ❌ `"no` `` `printf` `` `in core lib"`

A source-side regex can't reliably catch this (a code span *between* two quotes
looks like one *inside* a quote), so the guard scans the **generated HTML**:
`make docs && python3 devtools/check_doc_render.py` (wired into the `doc-render`
CI job). The same script fails on a dead relative link of the built site
(missing file or #anchor), which `docs-strict` lets through. Caught historically as `<tt>WH0</tt>`-style literals across the
window/hdma/math/sram tutorials.

## When to update each anchor

- **Version macros (`lib/include/snes.h:30-40`)**: in the same commit as
  the new `## [X.Y.Z]` heading in `CHANGELOG.md`. The pre-release checklist
  in `.claude/rules/release.md` enforces this.
- **ROADMAP "Current Status"**: at release-PR time, when CHANGELOG gets
  the new heading. One line, one commit.
- **Examples count claims**: prefer not to hard-code numbers in active
  rules. The canonical pattern is "every example" / "the full suite" —
  see `testing.md:14` and `nmi_audit.md:57` for the form. Hard-coded
  numbers belong in changelog snapshots and release notes only.
- **ABI prototypes in `compiler/ABI.md`**: whenever a public function's
  signature changes in `lib/include/snes/*.h`, update the matching worked
  example in `ABI.md` in the same commit — the signature line, the codegen
  push list, and the stack-offset table all move together.

## Adding a new anchor

If a new class of drift causes you pain ("test count moved and three docs
disagreed", "module list rotted", etc.), extend
`devtools/check_doc_drift.py` with a new `check_*` function, add a section
to this file, and add an entry to the workflow under `doc-drift`. Don't
solve a class of drift twice — solve it in the sentinel.

## What NOT to add to the sentinel

- Anything inherently dynamic (test counts that move every chantier; the
  full corpus is covered by `testing/luna_runner.py --coverage`).
- Pure prose (commit messages, README narrative). The lint should catch
  drift in *anchored claims*, not in writing.
- Anything CHANGELOG-frozen by design.

## When this rule does NOT apply

- Editing CHANGELOG entries for past releases.
- Files under `docs/` that intentionally describe a past state (release
  notes, migration guides).
- This file itself.
