# devtools/ — contributor-only scripts (never shipped)

For people changing the SDK. Python 3.10+, standard library only, run as
`python3 devtools/<script>.py` — except `vram_layout/`, whose generator
needs `ortools` (its README says how; the lint that gates the committed
output is stdlib). The game developer never sees this directory
(`.claude/rules/two_audiences.md`).

No script of this directory is run by a user build or copied into the zip
(since 2026-10-06; `check_doc_drift.py` anchor 17 keeps it so). The five
post-link checks `make/common.mk` used to run from here are `opensnes-rom
check` since 2026-10-05 (same verdicts on the 99 built ROMs) — the Python
originals stay for the contributor gates that use them — and the 0.x-name
hint is `opensnes upgrade` (the compiled CLI, `tools/opensnes`).

Every file here is named by a `make` target, a workflow, or an example
README; a script that none of them names is an orphan and is deleted
(review of 2026-10-05, lot 2).

## Sentinels and lints (`make lint` and the Lint workflow)

| Script | What it refuses | Target |
|--------|-----------------|--------|
| `check_doc_drift.py` | the eighteen anchored doc/code claims (`.claude/rules/doc_consistency.md`) | `lint-docs` |
| `check_doc_render.py` | un-rendered Markdown in the generated Doxygen HTML | `doc-render` job |
| `docs_relink.py` | (a build step, not a check) moves the site's links to an empty "X.md File Reference" page to the page itself | `docs` |
| `check_asm_abi.py` | a `lda N,s` whose comment names a parameter at the wrong stack slot (`abi_lint.md`) | `lint-asm-abi` |
| `lint_asm.py` | a `rep`/`sep` without its `.ACCU`/`.INDEX` marker | `lint` |
| `lint_commits.py` | a commit subject outside Conventional Commits, or an attribution trailer | `lint-commits`, the git hooks |
| `check_cproc_widths.py` | a new hard-coded width class in cproc's emitter not listed in `cproc_width_sites.txt` | `lint-cproc-widths` |
| `check_vram_layout.py` | a misaligned VRAM base in an example, or a `vram_map.h` that drifted from its `vram.spec` | `lint-vram` |
| `check_corpus_fresh.py` | testing a corpus older than the lib outputs | `tests`, `lint` |
| `check_bank_reads.py` | a bank-blind C read of bank $01+ data (silent failure) — also on every user link | `lint` (selftest), `common.mk` |
| `check_accu_width.py` | an immediate of the compiled C encoded at a width the CPU does not run it at (`lda.w #sym` after a byte store's `sep #$20` ran an operand byte as an opcode, until 2026-12-08); the widths follow `sep`/`rep`, `php`/`plp` and every branch into a label; the compiler stops on the same fault itself (`width_guard`) | `tests` (every `.c.asm`), `lint` (selftest) |
| `check_ci_downloads.py` | a `curl`/`wget` in the workflows or `scripts/` with no retry and no `# retried:` note (GitHub answered 5xx for an hour on 2026-11-08) | `lint` |
| `rom_hashes.py`, `compare_rom_hashes.py` | the sha256 of every example ROM, printed by each CI platform after its build, and the comparison of the lists (do clang and MSYS2 produce the same bytes?) | `opensnes_build.yml` |
| `check_tool_versions.py` | a compiled tool of `bin/` whose `--version` lacks the SDK release or the build commit (a stale or foreign binary) | `test-tools` |
| `check_nmi_wram_race.py` | the WRAM port (`$2180`) reached from an NMI callback (silent failure) — also on every user link | `common.mk` |
| `symmap/symmap.py` | WRAM overlaps, bank $00 overflow, RAM-band budget, the data-init terminator — on every user link and on the release ROMs | `common.mk`, the build workflows |
| `verify_toolchain.py` | a submodule HEAD that is not the one `compiler/PINS.md` pins | `verify-toolchain`, `compiler` |
| `link_modules.py` | a lib module that needs a symbol from a module it does not declare | `test-link-modules` |
| `toolchain_suites.py` | a regression or an XPASS in the upstream cproc / QBE / wla-dx suites (`toolchain-suites/*.txt` ratchets) | `test-toolchain-suites` |
| `gen_luna_doc.py` | `docs/tools/luna.md` that is not the pinned luna's own `--help` (`--check`) | `tests` |
| `check_debug_info.sh` | debug metadata leaking into a normal build, or `-g` emission broken | `opensnes_build.yml` |
| `check_submodule_pins.py` | a submodule commit named by the pushed commit that is on no branch of that submodule's remote: every CI job would fail at checkout (`--coherent` judges only the commits after `b42286eb`, which created it) | the pre-push hook |
| `check_clean_export.py` | an example that does not build from a clean export of the commit (`git archive`, `make clean`, `make`): a file the commit leaves out, often one `.gitignore` hides | `check-clean-export`, the pre-push hook |
| `release_smoke.py` | a release zip from which the starter or a scaffolded project does not build | `release-smoke`, the build and release workflows |
| `audio_assets/build.py` | (a generator, not a check) writes the examples' tracker modules and synthesized samples, composed for OpenSNES, and the Kenney (CC0) effects; `--check` says whether the committed files are what it writes. Needs ffmpeg. | `audio-assets` |
| `art_assets/build.py` | (a generator, not a check) writes the examples' Néo-Lumen level data from the pictures in `assets/neo-lumen/`: rooftop_run's tileset in map order, its map, its collision table and its skyline, and scrolling/tile_ring's archipelago (`tile_ring.py`); `--check` says whether the committed files are what it writes | `art-assets` |

Their unit tests: `test_check_doc_drift.py`, `test_check_nmi_wram_race.py`,
`test_check_vram_layout.py`, `test_asset_budget.py`, `symmap/test_symmap.py`
(`devtools-tests` job of `lint.yml`; `make test-devtools`).

## Fixtures: moved to `testing/fixtures/`

The twenty ROM projects that assert on the library, the compiler and luna
(`libtests*`, the compiler runtime ROMs, the stress ROMs, `benchrom`) live
under [`testing/fixtures/`](../testing/fixtures/README.md) since 2026-10-05,
with one list in the root `Makefile`. `compiler-tests/` keeps the
compile-time pattern checks (`cases/`, `run.py`).

## Benches and reports

| Script | Measures | Target |
|--------|----------|--------|
| `cyclecount/cyclecount.py`, `cyclecount/bench.py` | static 65816 cycle counts of the compiler's output for 34 functions against `bench_baseline.json`; `docs/BENCHMARK.md` is anchored to it | `bench`, `functional-tests` job |
| `sdkbench/run.py`, `sdkbench/workloads.c` | the same C built by OpenSNES and by PVSnesLib and timed on luna (master cycles per workload); the measured table of `docs/BENCHMARK.md`. Needs `PVSNESLIB_HOME`, so no gate runs it | `bench-sdk` |
| `libbench/run.py`, `libbench/scene.c` | the same library calls through OpenSNES and through PVSnesLib, timed on luna (master cycles per frame's worth of pad reads, scrolls, sprites, DMA, text) | `make bench-lib`; the Build workflow runs `--check` |
| `slotbench/run.py`, `slotbench/main.c`, `slotbench/slots.asm` | sprites at fixed VRAM slots against the dynamic engine, on luna: cycles per frame, frames to drain a burst, writes lost outside the blank. A report for a design decision, no gate | `make bench-slots` |
| `slotbench/scale.py`, `slotbench/scale.c` | the dynamic engine's draw pass with 4 to 128 sprites of 8x8, 16x16 and 32x32 changing frame: cycles per pass, frames lost, cost of one queued frame. A report, no gate | `make bench-slots` |
| `apustreambench/run.py`, `apustreambench/main.c` | the `apustream` module on a generated 23 KB stream, on luna: bytes a frame, the vblank part's end line and length, APU RAM against the stream, over tick work, late frames, regions and tick phases; the tick guard (lateness of each entry, from a log build of the receiver); the stream stopped with a header left on port 3, whose tick must go on (`stop`, exit 1 if not; `--receiver` replays it against another receiver source); `--define` builds the module from its source with a test `.DEFINE`; `--perframe N` records each picture's rows and the line of its tick (frames the receiver missed whole); `--rows N` makes every entry N rows (6 000 bytes; 1: 62 slots a table, the vblank part's longest search); `rearm`, NTSC with tick work 286 and 700 at two phases: the re-arm hold taken (`as_rmh` >= 1), frames under ceilings 10 % over the measured ones, APU RAM right (exit 1 if not); `hold`, two PAL phases where the tick's work covers the picture's top: the head hold taken (`as_held` >= 1), no run of more than 6 empty frames, APU RAM equal to the stream (exit 1 if not). A report, except `stop`, `hold` and `rearm` | `make bench-apustream` |
| `gapbench/run.py`, `gapbench/kernels.c`, `gapbench/kernels.asm` | twelve routines a game runs every frame, each in C and in assembly written by hand on the same data, timed on luna (master cycles a call, SlowROM and FastROM); the two must leave the same checksum. `--check` fails on a routine slower than `baseline.json` | `make bench-gap`; `make tests` runs `--check` |
| `placebench/run.py`, `placebench/bench.c`, `placebench/kernels.asm`, `placebench/place_old.asm` | `oamPlaceWorld()` against its previous body (`place_old.asm`) on the same batches, timed on luna (master cycles a call, SlowROM and FastROM; per sprite placed and hidden; one game's pass written as neutral rows); a row whose OAM shadow, `visible[]` and flags differ between the two gives no figure; the `mix` rows time the path with `big` (two sizes in one order) alone, per sprite placed small, placed large and hidden. A report, no gate | `make bench-place` |
| `twinbench/run.py` | the examples that exist in both SDKs, run side by side on luna with the same input script: master cycles of work per frame. The twins are ports, not the same source, so it reports and gates nothing; pairs found not to do the same work are listed in the script and left out | `make bench-twins` (needs `PVSNESLIB_HOME`) |
| `asset_budget.py` | static VRAM / CGRAM weight of an example's converted assets | `asset-budget`, `common.mk` (one line per link) |
| `sframe/sframe_count.py`, `sframe/test_sframe_count.py` | L4 S0: what static frames in the direct page would take, read from the side table the compiler writes into every `.c.asm` (with `QBE_SFRAME_DUMP=1` until S1, always since) (candidates, refusals under three edge models, placement, deepest chain, NMI-reachable frames, window fits); the test counts seven generated programs whose answer is known, and a faulted run. A report for a lot's decision, no gate | `make count-sframe` |
| `sframe/a1_count.py` | A1 S0: which functions could take their first integer argument in A (not exported, address never taken, first parameter of 16 bits or less, every call of the unit agreeing; read from the side table, the text and the IR kept by `CC65816_KEEP_IR`), what each call site and callee would gain priced on the text, the cost test, three wider variants; with a ROM, its `.sym` and a luna trace, each text instruction placed at its address and weighted by its executions. A report for a lot's decision, no gate | `make count-a1` |
| `sframe/i1_count.py` | I1 S0: what inlining the C functions of the same file into their callers would take (callee not exported, address never taken, not recursive; read from the side table, the text and the kept IR, reusing `a1_count.py`): every same-file `jsl`, the call overhead each would lose priced on the text (`jsl`, pushes that need no store, cleanup, the callee's frame and `rtl`), the ROM of the copies one level and nested, by callee size; with a ROM, its `.sym` and a luna trace, weighted by executions. A report for a lot's decision, no gate | `make count-i1` |
| `sframe/i1_calib.py` | I1 S2: recompiles the kept IR with `CC_TRACE_INLINE=1` and reads the trace beside the text: why each same-file call stays a call (the temporary room counted against the room used), bytes per IR instruction and the separator `IR size <= N` against 256 bytes (own and final size), free copies, jump tables, the size rule's candidates (`--write-set` for `i1_count.py --set`), the plan's per-unit and per-caller estimate; `growth` reads two `.sym` per unit. A report for a lot's decision, no gate | `make count-i1-calib` |
| `sframe/test_sframe_link.py` | L4 S1: `opensnes-rom place` and `check --objects` on every built example (empty window, nothing refused), the compiler's provoked fault `QBE_SFRAME_FAULT=noedge` refused by the check on a rebuilt example, and `place --what-if` against `sframe_count.py` (models closure_rev and closure) on every example | `make test-sframe`, `make tests` |
| `vram_layout/` | `vram.spec` → `vram_map.h` by CP-SAT (ortools, opt-in; six examples use it) | by hand, gated by `lint-vram` |

## Data files

`cproc_width_sites.txt`, `toolchain-suites/*_known_fail.txt`,
`cyclecount/bench_baseline.json`. The names 1.0 removed live in
`make/removed_api.txt` (shipped: `opensnes upgrade` reads it, and so does the
sentinel's anchor 16).

## See also

- [`tools/README.md`](../tools/README.md) — the shipped tools and the
  harness.
- `.claude/rules/two_audiences.md`, `.claude/rules/luna_tooling.md`,
  `.claude/rules/doc_consistency.md`.
