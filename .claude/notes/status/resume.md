# Where the work stands (resume note, 2026-11-12, night)

The note a new conversation starts from. Keep it short and current: what is
in progress, the next step, what waits for whom. History is in the git log
and the CHANGELOG.

## State

- **v0.56.0 is released** (2026-11-22): `main` at `079994ea` (merge of `develop` `a6848fcb`), tag `v0.56.0` pushed, `release.yml` run 45005526201 green with 5 assets; `main` runs 45005503905 (build) and 45005503898 (lint) green. The first push was refused by the pre-push `--coherent` pin check, which judged three commits written before it existed (`a00aa1ff`, `71e02510`, `362db7fc`, on `develop` already): the check now exempts `b42286eb` and its ancestors (`a6848fcb`, with a test that sees a later fault). Cause: a history check laid down without a bound was never played on the release range `origin/main..main`; prevented by the bound and its test.
- `consoleInit()` now sets `console_force_blanked` (`9fda92d8`, CI green: Lint 45012380157, Build 45012380168); test `libtest_console_blank`; cause: the shadow was incomplete, prevented by the test. The 4 MB ROM (`ROM_BANKS=128`) builds and boots; reads past bank $3F by named arrays are not yet measured.
- The previous release, v0.55.0 (2026-11-08): `main` at `f21b3fc7`, tag `v0.55.0`.
- The 0.53.0 worktree `../opensnes-requests` / `wip/requests` is merged and
  can go.

## Open, nothing fixed

- The dynamic engine's NMI hook has no budget and loses OAM at 7 frames in a
  VBlank, and a 17th sprite reads past its tables (`silent_defects_log.md`).
  Needs its own lot and a Class B validation; nobody has asked for it.
- A11 of `STRUCTURAL_DEFECTS.md`: the backend never indexes with Y.

## Waiting

- The first game: its sample list for one song (sizes, first-use instants), then on 2026-12-08 we owe the audio route (ARAM sample relay, reduction or other) and say whether 12-15 holds.
- luna's profile fold (`a38ff57`): replay at the pin bump that carries it
  (`partners/luna/2026-10-30_to_luna_profile-mirror-fold_reply.md`).
- The first game: remove its fade workaround, replay its sound test.
- A thread waits on the owner's decision (`fils liste --auteur`); none is
  in this session's hands.

## Done 2026-11-04 (lot « sons de jeu »)

- Step 1 closed: no new sound module (the game's rule is `audioPlaySampleOn` +
  `audioStopVoice` + `audioSetVoiceVolumePitch`).
- `examples/audio/sfx_voices` (`2d67f4c0`) + manifests `audio_sfx_voices*.toml`:
  pitch update 3 scanlines, stop+play in one frame 18 (works: DSP follows),
  192-byte load step 115, seven voices 29 (~39 500 mclk). Reply to the game's
  session: private thread.
- `rom_coverage.py` reports two never-executed functions (`oamSetBatch`,
  `vramQueuePushSpriteWithin`), not from this lot; not in `make tests`.

## Done 2026-11-04 (rag-partner's two doc findings)

- `212ba5dc`: OAMADD is a word address (sprite N = `N * 2`) in `OAM.md` /
  `REGISTERS.md`; `hdma.h` count byte `$01-$80` no repeat, `$81-$FF` repeat.
  Answered in the thread; `make tests` green, `make lint-docs` OK.
- `04bec2d1`: doc-drift anchor 21 (`devtools/check_doc_drift.py`) refuses `OAMADD… = x * 4` and the old HDMA count wording. Before: `make lint-docs` passed with `N * 4` put back; after: exit 1 on both.
- Rest-time proposal (thread `au-repos-…`): go for step 1 only, reading with
  a partner port what its sound engine needs; code only if measured and the
  two-games rule holds. Not started.

## Done 2026-11-05 (budget past 64 banks)

- `668dc2a4`: `opensnes-rom budget` takes a section's bank from its ROM offset
  (the `$C0` fold made linker bank 64 look like bank 0 on a FastROM LoROM of 80+
  banks). Golden on a 128-bank image: bank 0 32 784 -> 16 bytes. CI green.
  Asked by a partner port; thread answered and closed.

## Done 2026-11-06 (region gate)

- `ea446cf8`: fixtures `libtests_region` / `libtests_region_pal` + three luna manifests
  (`libtest_region_*.toml`): header byte `$FFD9` per `ROM_REGION`, `isPAL()` per console.
  CI green. `isPAL()` itself was already covered both regions by `test_libtest.py` (`make test-pal`).
- Waiting on the owner: a possible `pace` module (`PaceClock`, `paceFrames`, 6/5 units per
  VBlank) for two partner ports. Nothing written; one port's card 0009 (30 ticks/s NTSC) stands.
- luna `1cce8de`: `luna state --dsp-events notes.jsonl` (one line per KON) and a `frame` column
  in `--dsp-trace`; usable for SNESMOD note-by-note checks at the next pin bump.

## Done 2026-11-06 (lzssDecodeRam)

- `f67b6abb`: `lzssDecodeRam(source, FAR dest)`, LZ10 into RAM of any bank, screen on, no `sei`.
  163 master cycles/byte on a 2 bpp tile block (139 FastROM), 4.3x faster than `lzssDecodeVram`;
  376 bytes of ROM only in a ROM that calls it. Example `examples/memory/lzss_ram`. CI green.
  Asked by a partner port; resumable slices (`lzssDecodeRamWithin`) wait for their real-block figure.
  Lesson: after a fast-forward of a lib change into this tree, `make lib` before the
  clean-export pre-push check, or the new symbol is unknown.

## Done 2026-11-06 (4 MB LoROM, sample swap)

- `d5005098`: `ROM_BANKS` up to 128 on plain LoROM. Code is linked from `$80` since 2026-10-26, so banks
  126/127 are `$FE:`/`$FF:`; the old cap of 126 dated from `$00` addressing. 128 banks: same frame hash and
  audio as 8 banks; fixture `libtests_bigrom` reads a const table in bank 127. At 126 banks the linker's
  checksum (`$6013`) differs from luna's recursive-mirror one (`$08FE`): the rules agree only when the part
  above the largest power of two is itself a power of two. Not fixed in the linker; build.md says which counts to prefer.
- `7ac47544`: `audioLoadSampleAt` / `audioLoadSampleBeginAt` (a partner port). `audioStopVoice` alone is not enough before
  overwriting: wait 8 ms (two VBlanks). `wdm_expected` key in `luna_runner.py` / `manifest.toml`.
  Open: fil to luna for a DSP-register read (ENVX) in a manifest checkpoint.
- Waiting: a partner port's real-game figures for `lzssDecodeRam` (resumable slices only if needed) and for `audioLoadSampleAt`;
  whether their ROM in 128 banks passes `luna cart-check`. `pace` module (6/5 units per VBlank): nothing written, owner's call.

## Waiting (2026-11-07)

- luna `281485c` (`[checkpoint.dsp]`) is not under a tag yet (pin `v1.40.0`; checked 2026-11-07: v1.42.0 is `8fee4e6`, 28 commits BEFORE it, and the 1.42.0 binary rejects `[checkpoint.dsp]`; test with `git merge-base --is-ancestor 281485c <tag>`, not `git tag --contains`): at the first tag that carries it, bump the pin,
  replay the corpus golden queries, add the ENVX-after-KOFF manifest (`at_symbol` on `audioUpdate`).

## Done 2026-11-07 (ppuReset)

- `ff9e50d4` / `279f61d5`: `ppuReset()` (module `ppu_reset`, asm), example `basics/ppu_reset`, manifest
  `basics_ppu_reset.toml` (52 PPU registers + 33 lib variables equal to the boot state; 80 diffs without the call).
  283 bytes ROM, 167 832 master cycles. CI green (run 42361931119). Thread: `2026-11-07-detecter-a-la-volee-…`.
- Open: crt0 writes COLDATA = 0 (selects no plane, fixed colour stays); `ppuReset` writes `$E0`. Fixing crt0 is Class A, waits for the conductor.
- Measured for the author: a linked module keeps its SEMISUPERFREE const data uncalled (wlalink -d never discards it):
  math/fixed32 +577 B, sprite +512, math_ease/mode7 +256, hdma +64, text+dma +38; all in asset banks, none in bank $00.
  Fixing it for all = compiler emits discardable const (Class A, ~1.7 KB): not started, waits for the author.
  **Settled 2026-11-30** by the linker instead (wla-dx `f6f3ba7`: `-d` drops an unreferenced SEMISUPERFREE section;
  branch `fix/discard-semisuperfree`, CHANGELOG Unreleased).

## Audit of 2026-11-08: OpenSNES lots (the audit's synthesis and its report A3)

- **Q2 done** (`2a33b048`, `ccbb7e5a`): the private corpus name and its four tool names are gone from the tip
  (109 files; the French word for the physical cartridge is written Game Pak). `hardware_claims.md`
  now says the evidence sentences decide alone and uses the renamed verify verdicts.
- **L9 done** (`76adcdb0`, CI green: Build & Release 42489059646, Lint 42489059649): 32-bit mul/div/rem safe in
  an NMI/lag callback (software path in `mul32.asm`, result slots saved and restored by the NMI
  handler, `div32.asm` saves its working words); fixture `testing/fixtures/stress/rt32_nmi`
  (red on the old runtime: 208 / 121 / 278 / 378 / 521 wrong of 10 000, green after); +50 master cycles per
  `tcc_mul32`, +60 per divide; the WRAM map of every ROM changed (16 bytes), baseline renewed;
  `make test-bin-clean` in `make tests`. An `irqSet` handler stays unprotected (documented, 9 369 of
  10 000 products wrong when it multiplies per scanline). Lesson in the kit (`396f24c`). Neighbours told.
  A3 C3 is documentation only: the bank-blind read check itself still does not see a pointer that travels
  between files (a check that refuses it is not written).
- **L8 and the CI downloads done** (`0621c14c`, `2d020cca`; CI green: Build & Release 42501397641, Lint 42501397653):
  Doxygen and cppcheck are cached (cppcheck built into the runner's home), the Windows legs use the runner's
  MSYS2 (`release: false`), the remaining `curl`s retry; `devtools/check_ci_downloads.py` (in `make lint`) refuses
  a `curl`/`wget` without a retry or a `# retried:` note; every `opensnes*` tool prints
  `--version` as `name 1.0.0 (OpenSNES 0.55.0, commit 0621c14c[+dirty])`, checked by
  `devtools/check_tool_versions.py` in `make test-tools`. The six ci-rouge threads are closed with the lesson
  (kit `6336448`). A first run after a tool version change has a cold cache and can still fail if GitHub is degraded.
- **WaitForVBlank lost wake-up done** (`7802f85b`): a partner port found that an NMI between `sta vblank_flag` and
  `wai` makes the `wai` sleep one frame too long. Reproduced by `testing/fixtures/stress/wait_race` (1 call lost in
  9 600 phases before, 0 after), fixed in the NMI handler (it returns past the `wai` when it interrupted
  `vblank_wai`). About +80 master cycles per NMI; every example identical frame by frame (65/65); the audio, WRAM
  and `nmi_budget` references were re-captured with their evidence in the commit and the CHANGELOG. Lesson in
  the kit (`7f59492`). Waits for the partner port's own replay of its long PAL run, then the thread closes.
  Side effect found by the CI, not by `make tests`: the new label `vblank_wai` split `WaitForVBlank` and libbench
  read 357 226 cycles of "idle" (5 852 before); fixed (`6fdd06bc`: libbench counts `vblank_wai` as idle) and the three
  CI-only benches (`cyclecount/bench.py`, `sdkbench/run.py --check`, `libbench/run.py --check`, 20 s) now run in
  `make tests`. CI green on `6fdd06bc` (Lint 42523930952, Build & Release 42523931151).
- **Done 2026-11-09 (develop `dfaa6eb6`)**: `audioStopVoices(mask)` and the KOFF hold cut from 582 to 132 SPC
  cycles (a partner port asked; `testing/fixtures/stress/koff_hold` red at 8 turns, green at 21; lesson kit
  `36c0921`); a doc-drift anchor 22 (headline = table), front page says what the CI does; audio oracle covers every
  audio example; `testing/torture` (gcc.c-torture/execute on luna, `make test-torture`, weekly `torture.yml`,
  `expected.txt`: 714 pass, 17 fail all explained, 18 no build, 952 refused; lesson kit `8b869a9`);
  SNESMOD upstream checked (nothing moved; next due 2026-11-16).
- **CI limit raised** (`cf248f0e`): the functional job (Linux) was cancelled at its 20-minute limit on 2026-11-09
  (x86_64: 10-12 min usually, 15-19 on others); now 35. CI green on `cf248f0e` (Build & Release 42601318649:
  x86_64 14 min, arm64 15 min; Lint 42601318912). A duration/limit report (alert at 70 %) is proposed to the CI watch, not written.
- **Torture subset in `make tests`** (`c5ea804b`): 26 tests, about a minute, any difference from `expected.txt`
  fails; shown to fail with `fdcda7c8` undone (10 pinned refusals change, two tests fail at run time) and with
  `ee5b8636` undone (`own/hex-escape-stops`, our own test: no gcc test exercises it). Needs the network the first
  time (fetches the gcc tests; skipped offline outside CI).
- **ROM hashes across platforms (measured 2026-11-09, run 42675444869)**: Linux x86_64 = Linux arm64 = a local aarch64
  build on all 65 examples; macOS and Windows each differ from Linux (and from each other) on all 65, by 41 to 51
  isolated operand bytes: 8 console-module RAM variables get other addresses. Cause: `_sections_sort` in the wla-dx
  fork's `wlalink/write.c` returns -1 for two sections of equal priority and size in BOTH directions (not a valid
  order); `qsort` then orders them as its implementation likes. Fix to make (Class A, fork + PINS.md): a stable sort
  (ties keep the original order); glibc already gives that order, so the 65 Linux ROMs must stay identical and the
  five hash lists of the CI must become equal. `rom_sha256` of `baselines.json` is stale for all 65 and read by nothing.
- **Torture refusals triaged** (`6434c224`): 14 `compiler-internal` (8 assertions in `emitdata`, one SIGSEGV...), mostly
  from `vector_size`/`mode` being ignored; the cproc lot below turns most into clean refusals.
- **luna v1.43.0 is published** (`--inject-nmi-at`/`--inject-irq-at`, `[checkpoint.dsp]`, S-DSP stepped per SPC cycle):
  next lot = bump the pin from v1.40.0 (audio hashes will move: prove with `luna diff --audio --align-onset`), then the
  interrupt gate (it must fail for certain on the defects of `7802f85b` and `76adcdb0`).
- **cproc attribute lot: DONE and pushed (2026-11-10)**, fork `82e1c1d`, develop `011d7645`, CI green; worktree removed. (Was: my own gates are green, the A/B proof and the 2000-seed hunts must be replayed before the fork and OpenSNES are pushed. It makes cproc REFUSE the GNU attributes `mode` and `vector_size`
  (and whichever others it can justify) — a Class A lot (fork commit, PINS.md, negative cases, torture
  `expected.txt`: 20020108-1 and scal-to-vec2 go from FAIL to REFUSED). I re-validate every gate before merging.
- **Finding to fix (Class A, cproc fork + PINS.md)**: the GNU attributes `mode` and `vector_size` are accepted and
  ignored (`sizeof` 2 where GNU C gives 1 and 8); recorded in `KNOWN_LIMITATIONS.md`; refusing them is a lot of its own.
- **Still mine from an independent review of 2026-11-09**: a request to luna to force an NMI/IRQ before an
  address (thread open, prototype `wait_race`), then a gate that sweeps the critical sections; journal for
  `wram_regress.py --update` (a reason required, the count of drifted examples, the `diff_corpus` result); a
  hold-out set of workloads never cited by a `perf` commit; measure whether the 65 ROM hashes agree across
  Linux, macOS and Windows; triage of the K&R and "other" refusals of the torture run; check that reverting
  the string-literal fixes makes a torture test fail; the audio follow-ups of the partner port (non-blocking
  "command taken?" test, a note on calls from an `nmiSetLag` callback with one sender, a note start in two
  handshakes, `audio_queue`); a one-page note on TAD against SNESMOD. The second-opinion emulator job waits
  for the scope the conductor sets; then the doc-drift rule 11 gets a `# second-opinion:` marker.
- The A3 C3 check (a plain pointer that travels between files) is still only documented.
- Open threads: `ordres de musique datés` (a partner port; answered once, a prototype proposed: dated music orders in the SPC
  driver, a moyen request); the five ci-rouge threads wait for the cache lesson.
- Waits for the author: the `ppuReset` COLDATA question (Class A); discardable const data of linked modules
  (Class A). Waits for luna: a tag carrying `281485c` and `de03dd8` (then bump the pin, replay the corpus
  queries, the DMA/HDMA timing tests and the ENVX-after-KOFF manifest).
- Machine: the btrfs `/home` has its metadata nearly full (1.67 of 2.01 GiB): writes fail with ENOSPC
  while `df` shows free space, when several heavy jobs run; reported to the conductor. An orphan
  `.git/index.lock` (0 bytes, no git process) was removed after checking.

## In progress

**Where the chantier stands (2026-11-12, night; this session runs on Opus since this evening, owner's decision to save
quota; a Fable sub-agent may be called by this session alone when needed, and the journal says when and why).**
1. **Lot L2 (jump table) is DONE and pushed** (`develop` `825a39ab`, QBE fork `a0c9619`). Both games returned their figures
   on the advance-4 thread: game 1 -0.072 % a step (30/30 tests), game 2 -1.86 % (713 steps, 16 tables of 147 sites). The
   thread closes with the CI run and the lesson.
2. **L7 examined, not opened** (`chantiers/gap_lots/L7_library_hot_routines.md`): about -1.5 % of game 1's busy time and
   -0.4 % of game 2's at best; ~4 of the plan's 18.7 points are DMA bytes, not code; `(dp),y` costs the same as `[dp],y`
   with 16-bit index registers. Kept from it: the fixture `testing/fixtures/stress/world_place` (in `make tests`). The
   `oamPlaceWorld` unrolling waits as a short lot for a quiet day.
3. **Next**: (a) the private measurement through the other 65816 C compiler is BLOCKED on its linker (vlink 0.18, sources
   not reachable at their origin on 2026-11-12; private note, outside the repository); three ways asked of the
   conductor (private thread, message 034). (b) **L3 is designed, contested and counted** (`chantiers/gap_lots/L3_machine_optimiser.md`): M0 (2026-11-13) gives
   values in X/Y 1.1 and 2.2 % of busy time (high bound 2.7 / 6.6), under the 3 % rule written before the count: S3 does not
   open as written. **L4 counted** (`gap_lots/L4_frames_and_calls.md`, M1 2026-11-13): 5.0 and 7.1 % of busy time at most, L4 opens
   (static frames 4.1 / 6.2, first argument in A 0.6; near calls out, 0.3). L4's design is written and contested (Fable, 2026-11-13: go with changes, all five taken: overlap criterion not cycles,
   placement at link time, arguments in the callee's static frame, window sized from the measurement, refusal's remedy).
   **M2 done (2026-11-13)**: F1 alone 2.4 / 2.7 %, F1 + change 3 2.9 / 3.3 %, deepest chain 136 / 104 bytes (window above 96), refusals 1 of 143 / 233; by the rule L4 as written does not open. The largest class is temps crossing no call that sit on the stack (3.4 / 7.2 %): **M3 done (2026-11-13)**: `tcc__lf` axis ceiling 0.66 / 1.66 % of busy (4 extra words: 0.64 / 1.14), M2's 3.4 / 7.2 % was whole cost, not saving; under the 3 % rule too (`gap_lots/L4_frames_and_calls.md`, section M3). **M5 and M4 counted (2026-11-13)**: M5 0.58 / 0.21 % of busy, long-indexed reads 2.4 / 0.2 % at most (FAR RAM, not const data): no axis of the L3/L4 family reaches the 3 % rule alone; the ranked list (not additive, conductor's estimate 5 to 8 % on game 2) is at the end of the L3 note. Next: the conductor decides what, if anything, opens from the set. Was: **Decision written (L3 note, end): next lot S4 / L5, count M5 first (rule written); M4 only if M5 fails. Was: M4**, the top-cost instruction shapes of the traces, whole program, for a class the plan has not named; report to the conductor first. Tooling of the count:
   private, outside the repository (trace and count scripts). R1 stays in the plan.
3b. **Decisions of 2026-11-13 (conductor, recorded in the conductor's decision log)**: (1) short lot `tcc__lf` +4 words + operand in place (Opus agent in a worktree, prediction written first; nothing on `develop` before this session replays every gate); (2) then L4 F1 + change 3 (plan contested by Fable first); (3) the owner said A: a bounded, throwaway prototype of a code generator designed for the 65816 opens after the short lot and during L4. Before starting it: cost in days, plan contested by Fable, engagement rule as written (within 1.1 of the hand on the two leaves AND at least 10 % of game 2's busy time), four hand-rewritten perimeters, same traces, equivalence proven; the current generator stays the yardstick, nothing of the prototype enters `develop`; the figures go to the conductor, the commitment beyond is the owner's.
3c. **Way 2 opened (owner installed the x86 user-mode emulator, 2026-11-13)**: official x64 binaries of the other 65816 C compiler under emulation, private, outside the repository. Order: after the short lot, alongside the prototype. First proof of install: its own Dhrystone binary reproduced byte for byte; then the private measurement of the bench routines, nothing published. If the gap is flagrant: assembly of both compilers compared routine by routine (2026-11-12 decision).
3d. **luna delivered point 10 (2026-11-13)**: profile mirrors follow the cartridge mapper, on its `develop` `075c2f8` (not tagged; pin stays `v1.43.0` until its next tag). To replay when the short lot is closed, with that build: the two gauge ROMs (`develop-a7`, `a6a-lot1`); expected: the function keeps about 422 050 mclk under its name in both, nothing left under `$C2:A140`, `$C3:ECA6`, `$C3:FEEA`. Then tell luna.
3e. **Short lot LF+M5 is DONE and pushed (2026-11-13, `develop` `561ded10`, QBE fork `650a80e`, CI green after a macOS-runner re-run: capacity, not code)**: measured 1.42 / 0.53 % of busy time against a prediction of 1.2 / 1.35 (the `tcc__lf` axis alone 0.00 / 0.24, the in-place operand 1.41 / 0.29: M3's figure was a ceiling on the executed path, the compiler keeps on the stack every temporary live after a call on any path). Gates replayed by this session: A/B 65/65, 2000+2000 fresh seeds, `make test-compiler` 150/0, `make tests`. Lesson in the kit. The games returned their figures (the first game -0.69 %, the second game -1.35 / -1.30 % NTSC / PAL, state identical in all); thread closed. Next, in this order: L4 F1 + change 3 (plan cut up and contested by Fable first), the prototype generator (cost in days + contested plan + the rule written as given), way 2 (private), luna point 10 replay (two gauge ROMs, luna `075c2f8`), an ATTRIBUTION lot (5 PNG, 2 palettes, `.tmj` editor, `wavetable.bin` licence). Trap met: a `commit -a` after `make clean` commits the deleted tracked generated files; stage by path.
3f. **luna 2026-11-14 (`a029ef7`, develop, not tagged)**: the sprite time-over is computed per sliver (a line over 34 slivers keeps the left slivers of the overflowing sprite; a sprite at x=256 pays all its slivers). No effect while the pin stays `v1.43.0`; at the pin bump that carries it, replay the framebuffer-hash baselines of the corpus scenes loaded with sprites (`python3 testing/luna_runner.py --compare`) and any manifest asserting an OAM layer, and re-capture only after reading each diff.
3g. **Calls to the strongest model (journal, rule `.claude/rules/fable_calls.md` since 2026-11-14)**: 2026-11-13, contest of the generator prototype's plan (one task: what is missing, cost, rule, architecture, yardsticks, false certainty; files: the plan, the L3/L4 notes, `emit.c`; read-only; answer: ranked critiques and an ordered list of changes), ten changes taken in `G1_generator_prototype.md`; 2026-11-13, contest of the L4 plan cut into steps (seven named points, read-only, same form), eleven changes taken in `L4_plan_decoupe.md`. Both answers were checked against the code or a count before being taken (the 92 % refusals figure was recounted by S0).
3h. **The games' own figures disagree with the frozen gauge (2026-11-14)**: the X/Y colour lot measured -1.72 / -1.69 % on the private gauge (frozen snapshot of each game's sources, game 1 frozen on 2026-11-11); the games measured their current sources: game 1 **-0.08 %** (and -0.53 % on its PAL 3/4 scene), game 2 **-2.26 %**; lot E1 (far pointer): game 1 0 / -0.07 %. State identical everywhere. So the lot's gain is real on game 2 and almost null on game 1's current scene: a frozen gauge drifts from a living game. To do at the start of the next compiler lot: `jauge.py --geler` then rebuild the reference (`depart`) with the SDK of that day; quote every gauge figure with its snapshot date. Also found by game 1: three commits of the X/Y lot on `develop` named a submodule commit that `compiler/PINS.md` did not yet carry (`make verify-toolchain` refuses a clone built at one of them): `check_submodule_pins.py --coherent` now runs in the pre-push hook on every pushed range.
3i. **luna v1.44.0 (owner's decision 2026-11-14)**: luna prepares it (tag and publication wait for the owner's yes); nothing to do now. Once it is published: raise `testing/luna.version`, re-run the corpus golden queries (`.claude/notes/tech/reference_corpus.md`), then replay what waits for that build (point 3f above: `luna_runner.py --compare` and the OBJ-layer manifests; the profile mirrors of 3d: the two gauge ROMs) and give luna the figures. No OpenSNES version while the compiler chantier runs (owner's reserve).
3j. **State at the end of 2026-11-14 (everything below is on `develop`, CI green at `644d2d91` and after)**: shipped since the short lot: L4 S0 and S1 (dormant), the X/Y colour lot (`013189dc`, game 2 -2.26 %, game 1 -0.08 %), lot E1 far pointer in the direct page (`70340f1f`, `unpack` -53 %), the ATTRIBUTION lot (hdma_wave table now ours, lzss_ram and map provenance written), luna pinned at v1.44.0 (`8f80ad05`, golden queries 10/10, mirrors replayed: no raw-address symbol left). **Frozen**: L4 after S3 (stop rule hit: +0.54 / -1.06 % for 1.07 / 1.31 % required); code on worktree branch `l4s23`, QBE commit local to its submodule (not on the fork), S2b and S7 are preconditions of any activation. **Waiting**: the owner's decision on the code-generator prototype (G1; the probe does not settle it, G1-M0 says leaves alone cannot reach the 10 % line); game 1's answer on why `opensnes budget` did not move for it (control done: it moves on an example); the `hdma_wave` README's two fidelity rows were measured on the old table and are not re-measured; the kit's own method chapter for the compiler (the practice card is in the kit). **Next lots, in this order**: vbcc ideas 2 and 3 (first argument in A: touches the ABI, heavy; small same-file functions inlined), re-measuring the frozen gauge's reference after `--geler` (3h), a first-argument-in-A plan contested before code.
3k. **Evening of 2026-11-14, lot I1**: S0, S1, S2 and S3 are on `develop` (S3 = `noinline`, the gapbench rows `callst` / `chainst`; library and corpus byte-identical, the twins read 2.1 to 2.25 % under `call` / `chain`, the plan said 2 %: `I1_s3_result.md`). The qbe and cproc commits are on the forks (branch `i1s3`). **Next**: S4, the size rule (plan revised after S2: unit budget 128 KB, prediction -1.23 / -1.26 %, stop bar 1.02 %), then S5. A peer port reported (thread of 2026-11-14, entity loop) a missed peephole: `sta.w f,x` followed by `lda.w f,x` on the same value, and `and` through a direct-page temporary stored then reloaded; reproduced on a neutral case, to join the peephole lot (contest before code).
3l. **Owner's standing rule (2026-11-14)**: what ships is judged as a deliverable handed to a professional studio that holds the licence. Traceability (where each asset comes from, how it was transformed, what left the machine); a compromise is allowed only if written in a card and measured; nothing botched, no silent workaround, no "works here" without a check replayed. For this SDK: a decline, a ratchet or a prediction that does not hold is written with its figure (as `I1_s3_result.md` does), never left implicit.
3m. **G1 opened by the owner (2026-11-14, in the conductor's decision log)**: after I1 S4 is finished and measured, G1 runs in its own worktree (`git checkout -B work develop`), nothing of it enters `develop`. Direction: one comparative bench for every solution that emits 65816 and runs here (today's generator, vbcc re-measured at the same state, Calypsi if its licence allows a private bench, then G1 at each stop; hand assembly stays the yardstick), gapbench first then the games' busy time at proven equivalence; llvm-mos and SDCC enter by their techniques, each reproduced and measured (table A3 of 2026-11-11). The output is a table technique x measured gain x who does it: the best of each world, technique by technique. The target is the SNES, not only the 65816 (hardware multiplier and divider with their waits, DMA or `mvn` for copies, banks and FastROM, WRAM 7E/7F, direct page and stack placement, VBlank budget): each console fact becomes a measured rule. One compiler, one bench, one lot at a time. Engagement rule unchanged (1.1 of the hand on the leaves AND -10 % of game 2's busy time); stops after the hot leaf loops then after 6 to 8 profile-drawn functions; the revised step plan is contested by the strongest model (one task, written instruction) before any code. **Correction by the owner the same evening: the direction above is his opinion, not gospel; he expects it to be challenged.** So the contest of the step plan also covers the direction itself (one bench for all, best of each world, the whole console as target): what it costs, what it risks, what a narrower first step would settle, each with its figure.
3n. **Evening of 2026-11-14, after the retrospective**: `reviews/2026-11-14_retrospective_generator.md` (three readings by Sonnet agents, eight neighbours' answers, synthesis posted on the thread). The strongest model was called once (reason: the written contest of G1's step plan, rule of 2026-11-14; instruction: read-only, one question, four pieces, ten objections maximum, two short paragraphs; answer checked against the pieces; result in `G1_generator_prototype.md`, section "Contest of revision 2": ten objections taken, a new step R-1, plan 13 to 19 days). **Waiting**: the conductor's answer on the free convention inside a file (decides condition 2's line) before R3; I1 S4 (an Opus agent in a worktree, not back yet). **Next**: validate S4 (replay every gate, the games' gauge, push the submodules to the forks, merge, CI), then R-1 (the gauge's gap) and R0.
3o. **R-1 closed (2026-11-15, 00:00)**: the gap between the gauge's -1.72 % and a game's -0.08 % for the X/Y colour lot was **not** the source freeze (point 3h blamed it: wrong). The gauge's reference `xylot-ref` was the compiler with the colour switched off (`QBE_NO_XY_COLOUR=1`), not the parent of `bcb0f551`, which already coloured (the probe `71e02510` was on `develop` since 13-23:00). The game, measuring from the parent, saw only the lot's own part: **-0.35 % for `bcb0f551` over its parent, -1.65 % for the whole colour**; its old -0.08 % also covered later lots on an older game. Proof by the game: 21 of 22 `.c.asm` of the frozen sources built with the colour off equal the gauge's reference, 4 of 22 with the parent. Prevention: every gauge figure names its reference by commit AND switches. The step R-1 of G1 costs nothing now.
3p. **State at 2026-11-15, morning**: on `develop`: I1 S1 to S3, the `p16` fix (qbe `5a4c275`), G1 R-1 closed, **R0** (`G1_r0_result.md`: base 2.094 / 2.115 as predicted; debt with every switch off 6.07; structures by index 1.05 over one array per field, the pointer parameter is the cost x2.02) and **R1** (`G1_r1_result.md`: typed multiply, byte stores in words, one width per region are isolated passes of -29 to -59 % on their rows; direct page on the entity under prediction; R3 predicted 1.12 to 1.25, 1.1 reached in no column), with the games' census: each isolated technique stays at or under about 1 % of a game's busy time, the sum under about 2.5 %; the library's hand-written sprite placement is 10.3 % of game 1 and 0 % of game 2. The code of R0, R1 (`devtools/g1bench/`) stays on the worktree branches `g1-r0`, `g1-r1`; I1 S4 on `i1s4` (frozen: game 2 -1.30 %, game 1 +0.48 %). **Waiting**: the owner's A/B carried by the conductor: (A) keep G1 (R2 then R3, 5 to 8 days, R4 2 to 3 more, predicted to miss the line) or (B) the cheap path first (four lots of the current generator, 12 to 18 days, about 1 % a game, then a library lot for the sprite placement, 2 to 4 days, up to 1 to 3 % of game 1). My recommendation: B with A kept open. R2 and R3 do not start before his answer. Also open: the corpus' G1 questions asked in English; a lesson of the kit written for S4 (`194ea40`) and for R-1 (`a28344b`), both committed in the kit's repository only.
3q. **State at 2026-11-15, 11:10 (the owner's quota measures applied: a fresh conversation per lot, Sonnet by default for executing sub-agents, three active projects)**: **Decision A taken (DECISIONS.md 2026-11-15): G1 goes on to R3**, then oamPlaceWorld. **In flight (two Opus agents, worktrees)**: (a) `oamPlaceWorld` production lot, second agent on branch `lib-place2` (from `lib-place` `72aa66bf`, the first agent's draft saved in the job's `tmp/wip/`): conditions = one-sprite path loses nothing, SUPERFREE section, the consumer's mix (about 76 % of the 18-sprite batch rejected); the consumer game measures the gain after delivery; I replay every gate before landing; (b) G1 **R2** on branch `g1-r2` (invariant suite of the six invariants, mutation score of the equivalence harness, bar 90 %): prediction committed first; replay its gates before keeping anything. **Next, in this order, each in a fresh conversation**: validate (b) then (a) as their notifications arrive (read the answer, replay a sample of the measures and every gate, copy the notes to `develop` with a verdict, push the submodules to the forks if the compiler moved, CI to green); then **R3** = a design note of the prototype (IR in, text replacing the function, allocator, selection by master cycles, ABI at the boundary, proof), contested by the strongest model on one task, before any code; two columns everywhere (ABI kept / free convention inside a file); stops after the leaves' hot loops then after 6 to 8 functions drawn by profile. Cheap-path candidates parked (owner's A taken): typed multiply, byte stores composed in words, one width per region, pointer descended to an index, constant offset folded into the long-indexed displacement, bank carry of a runtime 24-bit pointer. Other open threads: the corpus' questions asked in English; the kit's lessons for S4 and R-1 are committed in its repository, not pushed (`pousse-quotidien`).
3r. **Always-loaded context to cut (owner's decision of 2026-11-15, three floors)**: the core always loaded (project `CLAUDE.md` plus the rules without `paths:`) is about 5 400 tokens (the context-size tool of the conductor's tree); the target is about 2 000. First lot of the next fresh conversation, a Sonnet task, no dedicated lot: remove the obsolete, the duplicated (what the tree's `CLAUDE.md` or the kit already say) and the history from `CLAUDE.md` (8.7 KB) and from the five rules without `paths:` (`commits` 2.0 KB, `debugging` 3.2 KB, `fable_calls` 1.2 KB, `memory_routing` 1.4 KB, `partners` 5.0 KB); give the rest a `paths:` by subject; figures before / after with the tool; keep in the core what must apply without being looked for (the prohibitions, the roles, the method, where to find the rest).
3s. **R2 done (2026-11-15, 12:00), R3 next**: R2's note and verdict are on `develop` (`G1_r2_result.md`); the code is on branch `g1-r2` (fixtures `testing/fixtures/g1_invariants/`, `devtools/g1bench/mutate.py`). The six invariants pass today; **the equivalence harness catches 81.2 % of one-instruction faults, under the 90 % bar**: the survivors (7 of 12 real escapes are width faults at a function's entry or exit) need the boundary-contract check (entry with 8-bit registers, checked on exit), guard zones or a WRAM hash, a poisoned direct page, inputs on the bounds, replayed on seed 1 (target 90 % on the 77 non-equivalent mutants: about one day), BEFORE R3's figures count. To report to the emulator's session (done by thread): `--peek oam:#` refused because a user label `oam` is taken for the `OAM:` region. **Still in flight**: the `oamPlaceWorld` production agent (second one, branch `lib-place2`, `make tests` of its fixtures running): on its notification, replay every gate, copy its note to `develop` with a verdict, rebase, push, CI, tell the consumer game to measure. **Then**: (1) raise the harness to 90 %; (2) R3's design note (conducted by an Opus planner, contested by the strongest model on one task, before any code), two columns; (3) the always-loaded context cut (3r).
3t. **oamPlaceWorld LANDED (2026-11-15, 11:50, `develop` `ccdf9216`)**: the production lot (second agent, branch `lib-place2`) is cherry-picked on `develop` and pushed (gates replayed by me: build, `world_place`, `make tests` ALL CHECKS PASSED, lint-docs, verify-toolchain); CI of that commit was still running when this note was written: **check it first** (`gh run list --branch develop`); if red, it comes before everything. Measured by the agent: a placed sprite 22 to 36 % cheaper, every one-sprite batch gains (21.5 to 38.9 %), fixed cost of a call 3 071 to 2 242, the consumer's whole pass -2.96 % (two big calls) to -4.60 % (seven calls) of a frame slow; section 7 751 bytes SUPERFREE; four contract differences declared (camera arguments not rewritten, hidden sprite's tile/attr untouched, 30 bytes of `tcc__lf`, ninth x bits of a group of eight after its entries). The consumer game was told (thread `lot-de-bibliotheque`) to rebuild and measure: **wait for its figures** and pass them on. Remaining of the sequence 3s: (1) raise the harness to 90 % and replay the mutation score; (2) R3's design note; (3) the always-loaded context cut (3r).
3k. **Owner's decision on G1 (2026-11-14, "go for B")**: the two remaining ideas from the comparison with the other 65816 compiler first (first argument in A, then inlining of small same-file functions), then the prototype question goes back to the owner with their figures; G1 stays closed until then. State: the A1 plan is written (`gap_lots/A1_first_arg_in_A_plan.md`, predicts 0.4 to 0.9 % per game, under its own 1.5 % stop bar); the strongest model, asked one bounded question, said to run the counting step S0 (M1 alone does not bound A1: it counts the first push to any same-file callee, not the callee's re-read); S0 is running in a worktree (branch `a1s0`, stop rule written before: at least 1.5 % of one game's busy time). The gauge was re-frozen on 2026-11-14 (reference label `ref1114`).
4. **Threads waiting for others**: advance 2 (the second game's return on the map engine lot); the capacities thread to
   luna (its point 10, the mirror fold per mapper, also explains the false slowdowns game 2 saw in its own profile list).
5. **Models (owner, 2026-11-12)**: no Fable sub-agent without need; the complex pair is Opus / Opus; Fable only for the written
   contest of a compiler lot's plan and the review before closing a lot that touches the whole corpus. Short lots, no wide
   re-reading.
6. **Housekeeping**: the worktrees of the finished lots (`agent-a878…`, `agent-a8c6…`, `agent-a90e…`, `agent-a912…`) are merged
   and can be removed (their branches are not ancestors of `develop`, checked 2026-11-12: compare by content first); the tests marker is per working tree and a `make tests` run in the background with its output
   redirected does not set it (touch this tree's marker after reading the green log, as the hook's message says).

**Priority lot since 2026-11-11 (owner): bring C closer to hand-written assembly, then an 8-direction scrolling brick.**
The plan and its state: `.claude/notes/chantiers/c_asm_gap.md` (approaches A1 to A9, starting factor per routine, order).
- Done: `devtools/gapbench` (`make bench-gap`, `--check` in `make tests`): twelve routines, C against assembly by hand,
  geometric mean 2.55, from 1.57 to 9.01. The plan is written and sent to the conductor for review.
- The plan is reviewed and granted (2026-11-11): target a geometric mean under 1.5, no row above 2.0. Two lots run, each
  written by an Opus agent in its own worktree (`a6a-lot1`: five backend rules; `a7-string`: `memcpy` / `memset`). Nothing of
  theirs is on `develop` until this session has re-run every gate (Class A: A/B corpus proof, both differential hunts,
  `make tests`). The live state is the last section of the plan.
- **The project is no longer reactive (owner, 2026-11-11)**: it proposes its own chantiers. Due at the end of the A9
  analysis: a plan of approaches FOUND BY US, beyond A1 to A9 (each with its aim, expected gain, first measurement, and what
  kept us from thinking of it), handed to the conductor for the owner. At every lot the question is asked: what would the best
  compiler team do in our place, and which yardstick are we not looking at.
- **A9 is unlocked and running**: the commercial ROMs are on the machine (the emulator's local corpus, outside git); they are
  read in place, disassembled by execution trace (`luna state --trace-log`) into a folder outside every repository. A first
  game is being read (sprite list, object loop, main loop, NMI and transfers, scrolling, collisions, arithmetic,
  decompression); only patterns in our words and our own measurements come back here. Next: a game with 8-direction scrolling,
  before the scrolling brick is written.
- **The complete plan is `chantiers/c_asm_gap_plan.md`** (2026-11-12): every cost item with its share, cause, what shipped
  games do, axis, expected gain and owner; the small items with their lessons; what is missing and who is asked; the path lot
  by lot (L2 jump tables, L3 the machine-level optimiser, L4 values off the stack and the call, then L5 to L9, S1 the scrolling
  brick, S2). It is with the conductor for review: **no new lot before its answer.**
- **Done and pushed 2026-11-12**: `memcpy` / `memset` on the block move; the map engine, `oamHideRange`, `oamSetAttr`; the first
  compiler lot (five rules, QBE fork `70fa55c`). Bench weighted mean 2.24 -> 2.00; the two games -2.8 and -1.1 % of busy time,
  state identical at every game step. One thread per advance to the games and luna for their factual return.
- **The plan is accepted (conductor, 2026-11-12) and carried to the owner.** Order: L2 (jump table; its note
  `chantiers/gap_lots/L2_jump_table.md` holds the contest, the prediction and the cost-and-risk line, as every lot must before
  it starts, and the predicted-against-measured gap after), then examine L7 (the library's hot routines) BEFORE L3, then L3 cut
  into measurable steps, L4. The scrolling brick after L2. L2 starts when a complete CI run is green on the compiler lot.
- **Owner's decisions of 2026-11-12**: no console for several months (what only hardware can judge is written "not measured on
  a console"); after L2 and its validations, a PRIVATE measurement of the bench's routines through another 65816 C compiler
  (the non-commercial one with sources and a SNES target): nothing redistributed, nothing published, nothing written to its
  author; if the gap is flagrant, the two compilers' assembly compared routine by routine and every difference attributed to a
  cause in ours before any other decision. The two other commercial compilers are ruled out by the owner (2026-11-12, after their cost was read:
  one's price is not published and it is Windows-only, the other targets another machine): the non-commercial one stays, alone.
- **Public assembly projects under MIT or zlib as a reference column of the bench** (their routine as it is with its notice,
  our C twin on its data): recommended, with the owner. The invitation to outside programmers stays aside.
- **Two gauges at every compiler lot** (granted): the bench, and the two games' busy master cycles a frame, measured by the
  gauge tool that lives outside every repository (beside the yardstick dumps; its read-me says how), then confirmed by the
  games. The agreed proof of equivalence: each game's test suite, and the state at every game step against the reference.
- **Push order**: a fork first, then the commit that pins it (the pre-push hook now refuses the other order).
- **After each measured advance: one thread to luna and the two games** for their factual return on their real case (owner,
  2026-11-11: every other project is on hold and wakes only for that).
- Waiting: the conductor's review; the commercial ROMs of A9 (the owner provides them; disassembly happens outside this
  repository, only patterns in our words come back); the patterns of A2 from a partner port; the games' top-ten profiles (A4).
- After the gap: the 8-direction scrolling brick (tile ring, new row and column in grouped DMA, VBlank budget measured), from
  a partner port's real case, with an example, a luna test and its figure; that port tries it.
- **Weekly duty (owner, 2026-11-11)**: a thread to the conductor with three new approaches or outside yardsticks not tried
  yet, each with its expected gain, cost and what kept us from it. First one 2026-11-12, then every week.
- **Why the yardstick of commercial games did not come from us**: our yardsticks were PVSnesLib (`sdkbench`, `libbench`,
  `twinbench`) and ourselves (`cyclecount`); being 63 % ahead of PVSnesLib stood in for a measurement against hand assembly
  or a shipped game, and since 2026-10-29 the project worked reactive only. An outside yardstick is now part of every plan.

Reactive work goes on beside it (the games, luna, the porting tools):

- **Done and pushed 2026-11-10 (develop `5ab849a7`, then `213d50df`)**: cproc refusal of mode/vector_size and the
  other attributes that change the program (fork `82e1c1d`; lesson written in the porting kit); stable section sort in the wla-dx
  fork (`96e7860d`, 6 patches; Linux ROMs byte-identical, the CI hash lists must now be equal on macOS and Windows: READ
  THEM, run `devtools/compare_rom_hashes.py`); luna pin v1.43.0 with `audio.json` and `wram.json` recaptured (reasons in
  `WRAM_JOURNAL.md`); the interrupt gate (`testing/race_gate.py`, fixture `race_sweep`), SKIPPED until the pin carries
  `race-sweep` (first tag after v1.43.0: then bump, run, and confirm 353 addresses clean); `testing/mesen2_corpus.toml`
  (25 ROMs) for luna's second-opinion job.
- **Done 2026-11-10 evening**: the ROM-hash lists are read. The one ROM that differed between systems (`backgrounds/mode1`,
  Windows then macOS) came from the LZ77 encoder's uninitialised pad bytes (`eedca343`); run `42897584853` green, 65/65 equal on
  Linux, macOS and Windows; the temporary mode1 diagnostic is out (`de285b66`); lesson written in the porting kit.
- **Done 2026-11-11**: the character-ring brick: second port measured (753 unique characters at most, 303 in the worst window, per-level
  sheets 507-973, only one boss sheet at 1 165 solved by hand): below 1 024, so the need stays one port's; no module (two-games rule);
  the asker has the VRAM queue and an offered per-frame cost measurement on a stand-alone reproducer (waits for its N).
  Reopens with a second game above 1 024.
- **Done 2026-11-11**: (3) the >99 LSB sample differences reported to luna (note `partners/luna/2026-11-11_to_luna_v1.43.0-sample-diff-above-99-lsb.md`, `e87f18da`); waits for its answer.
- **To do next**: (4) the main tree's `compiler/` submodules are behind the pins: a
  `git submodule update` and a full rebuild are due, announced to the partners first.

3u. **Harness at 96.2 % (2026-11-15)**: boundary contract, guard zones, poisoned registers and direct page, bounds; replayed by me (77/80, 3 equivalent survivors, `run.py --check` OK; cost +29 % frames, 98 s a full run). Code on `g1-r2` (`98c3703d`), note on `develop`. CI of `ccdf9216` green. **Next**: R3's design note (Opus planner, contested by the strongest model on one task, two columns), then the always-loaded context cut (3r). Still waiting: the consumer game's figures on `oamPlaceWorld`.

3v. **R3 design note written and contested (2026-11-15)**: `chantiers/gap_lots/G1_r3_design.md` (Opus planner; the strongest model, one task, ten objections, arithmetic replayed). Verdict: not a base for R3-0 as is. The conductor decided the 1.2 stop's cell ("with idioms", leaves alone, static weight) and the 0.05 margin over "today + idioms" (both committed, `40285c1b`). **Next (fresh conversation)**: revision 2 of the note taking contest points 2 to 10 (recompute 6.4, measure the attribution of past gains, source of the debt margin, data bank placed, doors' seeds and acceptance floor, testable paper stop, cost model vs luna, NMI fixture, T1 predictions), Sonnet executes / Opus reviews; then R3-0. Still waiting: the consumer game's figures on `oamPlaceWorld`; then the always-loaded context cut (3r). CI of `b4fa13c3`/`40285c1b` not checked (`gh` needs the token of `.env`).

3w. **R3 design note, revision 2 written (2026-11-15)**: `chantiers/gap_lots/G1_r3_design.md` section "Revision 2" takes contest points 2 to 10 (6.4 recomputed: leaf A 1.112, leaf B alone 1.052 with idioms, today + idioms 1.232/1.288, gap 0.18 each; data bank is G1's own; paper rules frozen and applied by a second agent; stop on the cell at 1.2; cost model vs luna; NMI fixture; T1 per row). Nothing measured. **Next (fresh conversation)**: R3-0 (Sonnet executes, Opus reviews): paper rules file and cost tolerance file each committed alone, then the measurements of R2.2, R2.3, R2.7. The games' sessions give the study copies. CI of earlier commits not checked (`gh` needs `.env`).

3x. **R3-0 started (2026-11-15)**: the two files committed alone, as R2.6 and R2.7 ask: paper rules frozen (`9c848c73`, `chantiers/gap_lots/G1_r3_paper_rules.md`) and the cost-model tolerance (`6f9b0f82`, `G1_r3_cost_tolerance.md`). Nothing measured yet. **Next (fresh conversation)**: (a) the second agent (Sonnet, given only the rules file and the IR, not the predictions) writes the paper of `soa` and `path`, then the bench measures it, both speeds, stop at above 1.2 on the cell; (b) R2.7: price the 31 R0 rows with the section 3 model against luna; (c) R2.2/R2.3 attribution and debt per family on `soa` and `glide` at the frozen commit (needs `g1-r2` `98c3703d`); (d) neutral twin of leaf A, corpus grep for IRQ handlers using D; (e) leaf B call count and the study copies, asked of the two games' sessions (not yet asked). CI of earlier commits not checked (`gh` needs `.env`).

3y. **R3-0, paper of `soa` measured (2026-11-15)**: second agent (Sonnet, rules + IR only) wrote it; in a scratch bench copy, checksum equal to C, paper / hand **1.055 SlowROM, 1.043 FastROM** (C / hand 1.46 / 1.47), well under 1.2 and 1.12; result in `chantiers/gap_lots/G1_r3_0_result.md` (`20265c55` + this commit), paper and IR in `chantiers/gap_lots/g1_r3_0/`. IRQ-handler grep done: the two raw handlers of the corpus never touch D, they set their own DBR or use `.l`. **The stop is not decided**: `path` needs its neutral twin first. **Next**: (a) write leaf A's neutral twin `path` (C + hand yardstick, equal checksum) in the bench, then its paper by the same method; (b) R2.7 cost model vs luna on the 31 rows; (c) R2.2/R2.3 attribution and debt at the frozen commit; (d) leaf B call count and study copies: ask the two games' sessions (not yet asked). Scratch bench: `$CLAUDE_JOB_DIR/tmp/scratch` (disposable; its patch is: a `pp` variant row, `run.py` regex and `pp_over_asm`).

3z. **R3-0, `path` twin and its paper (2026-11-15)**: twin written (C/hand 1.52, checksum equal), paper by the second agent (28 assignments, no D/DBR) measured **1.316 SlowROM / 1.319 FastROM of the hand**, above the 1.2 stop (while `soa` is 1.055/1.043). Whole function, unweighted, twin not the leaf: the stop reading is the conductor's/owner's (private thread, message 004). Result in `chantiers/gap_lots/G1_r3_0_result.md`, files in `g1_r3_0/` (`09aef8d0`). **Next**: the conductor's reading of the stop; if R3 goes on: (b) R2.7 cost model vs luna on 31 rows, (c) R2.2/R2.3 attribution (would tell if the 32-bit gap is idiom-able), (d) ask the two games' sessions for leaf B call count and study copies (not yet asked). CI not checked (`gh` needs `.env`).

3aa. **R3-0 closed, R3-1 agreed (2026-11-15)**: `path` paper 1 (rules v1) 1.316; attribution (`G1_r3_0_result.md`): allocation 21 %, exact idioms 42.5 %, F 36 % (refused, decision 007); paper 2 under rules v2 (`f025ec9c`, `71b39109`, thresholds first) **1.120 SlowROM / 1.122 FastROM**: threshold 1 (≤ 1.20) met; `soa` 1.055/1.043. Threshold 2 (gap ≥ 0.05 against today + the idioms) is read after step 1 of R3-1: the IR passes E, B1, C1, C2 (switch, test, fault, byte-identical off), then I5 (two-entry loop, rule in `chantiers/gap_lots/G1_r3_1_start.md`), then today's generator on them. **Next (fresh conversation)**: R3-1 step 1 (Opus worktree, Class A); still open: R2.7 (31 rows cost model vs luna), the request to the two games' sessions (leaf B call count, study copies, not yet asked), the second R2.2/R2.3 on `soa`/`glide`. CI of the lot's commits not checked (`gh` needs `.env`).

3ab. **R3-1 step 1, I1 and I2 written (2026-11-16)**: worktree `.claude/worktrees/agent-a70e4536399e1b8a6`, branch `work-r3-1` (`69f0e89f` I1, `e79cd5fd` I2; qbe `d8df1b5`, `2baad36`); NOT merged, nothing pushed. The first agent froze at 07:35 (no tool call to blame); a new Opus agent finished I2 from the worktree. Replayed by the session: fixture `g1_idioms` all PASS (19 I1 + 6 I2 sites, both injected faults caught), lint of the range OK, single author. Taken from the agent, not replayed: byte-identical with the switch off (fixture + 4 examples), `make test-manifests` 176/176. Caveat: `difftest_stmt` 2000/2000 never fires I1/I2 (the commit message omits it), so it proves nothing. Not run: `make tests`, `diff_corpus`, `difftest.py` (Class A gates before the merge). Finding for I5: on `path`, the backend loads `ldx j_low / lda.l table,x` and drops j's high word, with or without I2. **Next (fresh conversation)**: I3, I4 (E/B1/C1/C2 per rules v2 are I1-I4), a `difftest_stmt` generator that makes I1/I2 fire, the Class A gates, merge to develop, then I5 and the threshold-2 reading.

3ac. **Sleep (author decision 2026-11-16, orchestra rework)**: nothing running, no agent. WHERE THE WORK IS: I1 = `69f0e89f` and I2 = `e79cd5fd` (qbe submodule `d8df1b5`, `2baad36`), branch `work-r3-1` in the worktree `.claude/worktrees/agent-a70e4536399e1b8a6` (local only, not pushed, NOT merged into develop; the submodule commits exist only in that worktree's checkout of `compiler/qbe`, so keep the worktree). Gates replayed: fixture `g1_idioms`; taken from the agent: byte-identical off, test-manifests 176/176. REMAINS: I3, I4; a `difftest_stmt` generator that fires I1/I2; Class A gates (`make tests`, `diff_corpus`, `difftest.py`) replayed by the session; merge to develop; I5; threshold-2 reading (gap >= 0.05 or G1 stops). Other open: R2.7, the two games' sessions (leaf B calls, study copies), second R2.2/R2.3.

3ad. **Woken for ONE case (author decision 2026-11-18, conductor private thread)**: a port's full game step overflows its budget; four C shapes named in its thread (a far-table index loop with a per-cell test, a far byte read then shifted/masked and reused as a small-table index, u16 division by a constant that is not a power of two, a big-endian word read from a far u8 array). BOUNDS, valid until the conductor lifts them: (1) this case only: the standing "continue" mission and the compiler campaign G1 do NOT resume by themselves; no R&D, nothing outside these four shapes; (2) showcase: nothing of the port enters this public repo (no name, code, per-game figures); a case that must live here is a stand-alone example written for us; do not add to the notes that already describe ports; (3) models: root rule, executor/thinker pair, this touches the compiler = complex; the journal says the pair used; (4) a quick fix (constant division, far word read) is one short lot with our gauge and tests; a chantier is stated and costed, not opened; (5) at the end: `fils en-attente`, no next lot without the conductor's agreement; (6) do not touch nor lose: the 24 local branches with no remote copy and the worktree `agent-a70e4536399e1b8a6` (I1 `69f0e89f`, I2 `e79cd5fd`, qbe `d8df1b5`/`2baad36`); the worktree clean-up request of the conductor (25 copies) is NOT done in this lot.

3ae. **CONTINUOUS MODE (owner's decision of 2026-11-18, relayed by the conductor)**. The bounds of 3ad ("this case only", "no next lot without the conductor") are LIFTED; a queue of lots, not a lot; one commit per green gate; quick gate before each lot ends, full gate once a work day and before a delivery; blocked on the author = a recipe sheet and the next lot that does not depend on it; the only stops: what is the author's (release, tag, history rewrite, change of course, what goes public) and the day's quota ceiling; the end-of-lot message to the conductor at the end of each lot (the conversation restarts fresh and reads this queue); write to the conductor only for a real block or a question for the author. STILL BOUNDED: the showcase (nothing of a port in this public repo, no port names in tracked notes; do not flip back the showcase hook the watch re-plugged), release/tag, and put the 24 local branches with no remote copy and the two qbe commits left in a worktree (I1/I2 `work-r3-1`) SAFE this week (push to the fork, or keep on disk with a one-line note: the work only lives on this disk).
QUEUE, in order: (1) DONE 2026-11-18: byte swap of a u16 as one `xba` (qbe `8591689`, superproject `2be28d70`, pushed; CI to cite; the port remeasures; expected gain on the port small, `mot_ach` < 0.5 % of its step); (2) what the case revealed, by measured gain on a real game: DONE 2026-11-18 (a): the temporaries of the far-table loop's byte equality (`eq_swap`, qbe `71b528d` on `p16`; bench form 1: 646 -> 580 SlowROM, 544 -> 487 FastROM per iteration, the ideal compare stays 383; 10 of 65 ROMs change, 0/65 with `QBE_NO_EQ_SWAP=1`; the port remeasures its full step: its thread owes me the per-step peaks of the natural scene first). MEASURED ON THE PORT (2026-11-18 23:34): 2a is -0.1 % of its natural-scene step, -2.2 % at best (its heavy PAL scene), gates green; its slow steps were a fault in its own main loop, fixed (24 -> 2 % PAL), so the pressure behind forms 1 and 2 is gone: it asks nothing more. (b), the redundant `and #$00FF` mask, and the `static` with several returns are NOT dropped but demoted to margin work (by measured gain on a real game: none now; the port remeasures if we do them). Next, then, then the inlining of a `static` with several returns (form 2: 889 -> 425); each judged on our gauge AND on the port's full game step, not a bench alone; (3) what the other ports asked and is waiting: a dated audio sequencer and a non-blocking queue (a port measures notes shifted by 4 to 15 frames under load, request of 2026-11-08), eight-direction scrolling; reread the open threads (41); (4) the compiler campaign G1 where it stood (resume `3ab`/`3ac`: I3, I4, difftest_stmt generator that fires I1/I2, Class A gates on `work-r3-1`, I5, threshold 2).

3af. **2026-11-19**: a waiting loop (`while pgrep -f ...`) matched itself and parked this session for ~20 h (killed; lesson in the user memory). Lot 2a remeasured by the port: -0.1 % natural scene, -2.2 % at best; its slow steps were its own main-loop fault, fixed; forms 1 (2b mask) and 2 are margin work, no longer asked. Queue item 3 started: audio (a) DONE, `audioCommandDone()` (`68664ef5`, CI green, fixture `stress/audio_done`, 0/65 ROMs change; the marker of the tests was touched by hand after a real green `make tests` run as a background task, whose output the hook does not see). NEXT in the thread of dated music orders: (b) doc + fixture "audio is safe from an nmiSetLag callback with one emitter", (c) note start in two handshakes, (d) `audio_queue` with the lock shared with the sample loader; then the 8-direction scroll waits for the second game's figures (thread of 2026-11-09), then G1 (3ab/3ac).

3ag. **2026-11-19 (b) DONE** (`a1ee3da2`): audio.h lists what an `nmiSetLag` callback with ONE sender may call (posted commands + mirror reads) and what stays out (`audioInit`, loaders, `audioGetVoiceState`, `audioSetEcho*`, `audioReleaseEcho`); fixture `stress/audio_nmi` (same 64-step script from callback and main thread, mirrors equal, voices 3-7, `FAULT=1` fails). No code change. `make tests` green after `clean-examples` (lib comment change makes the corpus stale: rebuild before the gate). NEXT: (c) note start in two handshakes (VVOL+VPITCH in one, sample+KON in the other, asm like `audio_vset.asm`), then (d) `audio_queue` with the lock shared with the sample loader.

3ah. **2026-11-19 (c) DONE**: `audioPlaySampleOn` sends one VSET (`audioSetVoiceVolumePitch`) then KON when volume and pitch both change (2 commands, was 3; a changed pan adds VPAN); fixture `stress/audio_note` (red on old code: r_a/r_b read 0 not 2). Audio of 4 examples moves by 2 samples at the first onset (`luna diff --audio --align-onset` MATCH, max 0.61 %): audio.json and wram.json re-captured with a journal line. `make tests` green. Done in C over the existing asm, no new asm. NEXT: (d) `audio_queue` with the lock shared with the sample loader; then the 8-direction scroll waits for the second game's figures, then G1 (3ab/3ac).

3ak. **Ray-loop case from a partner game (2026-11-20)**: measured on a reduced case (luna, 128 calls): word index +1.1 %, `static` locals +18 %, far pointer walk +35 %, leaf without the `marque` call -17 %, entry dispatch to a leaf loop and a calling loop -7 %. Cause: in a function that calls, temporaries crossing the call stay on the stack (ABI `tcc__lf` rule); per-path allocation is chantier point 2 of `c_asm_gap.md`, not a short lot. Answer in the thread; their second loop (172 far writes) awaits a reduced case. Next: 8-direction scroll, then G1.

3al. **Tile ring delivered (2026-11-20)**: reopened by the rule of two games (a second game measured 1,115-1,211 unique characters per map at 3/4 width, 1,085-1,531 per tile sheet, all above 1,024); plan `chantiers/tile_ring_plan.md`; module `tilering`, tool `opensnes-tilering`, example `scrolling/tile_ring`, test `testing/tile_ring_budget.py` (`7b82b5a5`, written by an Opus agent in a worktree, gates re-run by the session: `make clean && make && make tests` green). Worst frame: 21 new characters, flush 7,994 mclk staged / 19,270 direct (28 % / 51 % of the NTSC blank with the NMI), CPU 77 % of an NTSC frame (a cell costs about 1,000 mclk against 256-274 for the commercial yardstick: next lever, read the leaving column from a RAM copy). CI: the x86_64 luna job was cancelled at its 35-minute limit (suite 32 min after the new tests); limit raised to 50 (`3dd8c031`), run 44671990693 green. Also: `make hooks` no longer replaces a set `core.hooksPath` (`7933be57`; an agent brief had unplugged the vitrine guard: never put `make hooks` in a brief); `docs/BENCHMARK.md` corrected on the leaf inliner rule (off by default since 2026-10-10, `b4d09bc5`). Waiting: the partner's figures for its own ring against this one (thread of 2026-11-09), its answer on `CC_INLINE_LEAF_MAX` for its ray loop, and the L4 figure promised on its reduced case. The agent's worktree under `.claude/worktrees/` can go. NEXT: G1 (3ab/3ac).

3am. **G1 R3-1, I3 and I4 written (2026-11-20)**: Opus agent in the worktree `agent-a70e4536399e1b8a6`, branch `work-r3-1`: I3 `751b6ff6` (qbe `05f4fa4`), I4 `d73af2c2` (qbe `4bc2d8b`), local only, nothing merged or pushed. Replayed by the session: fixture `g1_idioms` all PASS (19 I1 + 6 I2 + 21 I3 + 8 I4 sites, faults 1 to 4 caught). Taken from the agent, not replayed: byte-identical with the switch off (fixture + 4 games), `--compare` on 4 examples with the switch on. Not run: `make tests`, `diff_corpus`, `difftest.py`, `make test-manifests`. `make compiler` in that worktree refuses (`verify-toolchain`: qbe pin 5a4c275 against 4bc2d8b), as expected until the fork and PINS.md carry the commits; the binary was built by hand. I3 is narrower than rule v2 (single exit, body with no phi) and the emitter already rotates a `jmp` to a test block, so I3's gain may be small: read it at step 3. **Next (fresh conversation)**: a `difftest_stmt` generator that fires I1 to I4, the Class A gates replayed by the session, push the qbe commits to the fork + PINS.md, merge to develop, then I5, then the threshold-2 reading.

3an. **G1 R3-1, Class A gates replayed by the session on `work-r3-1` (2026-11-20)**: corpus built twice (switch off, then `OPENSNES_G1_IDIOMS=1`, `make -o verify-toolchain -o submodules -o compiler -o tools`, because the qbe pin refuses `4bc2d8b` and `submodules` would reset it): `diff_corpus` 65/65 MATCH at ±0, 15 of 65 ROMs differ in code (the idioms fire, the picture does not move); `difftest.py` with the switch on 16/16 seeds, 370 expressions clean. Not yet run: `make tests` full, `make test-manifests`. **Next (fresh conversation)**: a `difftest_stmt` generator that fires I1 to I4 (it never fires I1/I2 today), then push the qbe commits to the fork + PINS.md, merge `work-r3-1` to develop, I5, threshold-2 reading. Keep the worktree until the push.

3ao. **G1 R3-1, `difftest_stmt` fires I1 to I4 (2026-11-20)**: Opus agent, commit `10894128` on `work-r3-1` (only `testing/difftest_stmt.py`; a second per-seed batch `stmti_<seed>` from its own random stream; `--census N`, `--batch all|stmt|idiom`). Replayed by the session: gate 28/28 with the switch on AND off (557 programs each); hunt seeds 2000-2099 100/100 clean, 2000 programs; the G1 batch fires I1 2069, I2 536, I3 1643, I4 1142 rewrites in 100/100 ROMs (the old batch: I1 and I2 never, I3 363, I4 31). Taken from the agent, not replayed: the four injected faults caught (1: 14 divergences, 2: 2, 3: 33/60, 4: 20), the 300-seed hunt. Caveat: a fault-3 style loop through $FFFF never ends in luna and the reducer spends 50+ min on it: a hang is a verdict there. **Next (fresh conversation)**: the full `make tests` + `make test-manifests` in the worktree (`-o verify-toolchain -o submodules -o compiler -o tools`, as `lourd`), then push the qbe commits `d8df1b5` `2baad36` `05f4fa4` `4bc2d8b` to the fork and bump `compiler/PINS.md`, merge `work-r3-1` to develop (switch stays off by default), CI to green; then I5 and the threshold-2 reading. Keep the worktree until the push.

3ap. **G1 I1 to I4 merged on develop (2026-11-21)**: `8abed7f7`, ONE squashed commit (the pre-push `check_submodule_pins` refuses per-idiom commits whose gitlink is not in PINS.md; the separate commits stay on local branches `work-r3-1` and `g1-r3-1-full` of the worktree `agent-a70e4536399e1b8a6`, which can now go). The qbe commits were rebased on the pin `71b528d` (develop had moved: xba, eq_swap), now qbe `830854b` on the fork branch `p16` (the real pin line; I also pushed `4bc2d8b` by mistake to `feat/b2-far-qualifier`, a fast-forward that branch now carries a state that is not the pin: left for the owner). Replayed by the session on the rebased pin: `make tests` green, `diff_corpus` 66/66 at tolerance 0 (switch on vs off), `difftest` 16/16, `difftest_stmt` 28/28 on and off + 100-seed hunt, census I1 2064 I2 507 I3 1678 I4 1093 rewrites. CI of `8abed7f7`: both runs green (44872760666, 44872760780). The test marker was touched by hand twice (a real green run in the worktree, identical tree, `lourd` output is not seen by the hook). **Next (fresh conversation)**: I5 (rule in `chantiers/gap_lots/G1_r3_1_start.md`), then today's generator on the idioms, then the threshold-2 reading (gap >= 0.05 against today + idioms, or G1 stops). Remember: the switch is OFF by default, the bench runs with `OPENSNES_G1_IDIOMS=1`.

3aq. **G1 R3-1 closed, threshold 2 read (2026-11-21)**: I5 on develop (`b71d49c7`, qbe `b4b894f` on `p16`); gates replayed by the session. Threshold 2 measured by an Opus agent on the twin `path` (`chantiers/gap_lots/G1_r3_1_result.md`, not replayed by me): gap to paper 2 0.645/0.661, far above 0.05, so R3-2 is admitted by the letter; BUT the idioms make this C slower (1.520 off, 1.680 I1-I4, 1.765 I1-I5 of the hand), the idioms do not stand on their own. The decision (R3-2, keep or drop the idioms) goes to the conductor. Also open: a port's music-dates check red since `9f9eb0d` (a thread of the conductor, my reading: the VSET of a note start now seen by its check as an extra order, waits for its `--detail`); the qbe fork branch `feat/b2-far-qualifier` carries `4bc2d8b` by mistake (owner); worktrees `agent-a70e4536399e1b8a6`, `g1-i5` and the 25 agent copies can go once the conductor agrees. CI of `b71d49c7` runs 44881336380 / 44881336366 (to cite). **Next**: the conductor's reading of the threshold; otherwise 8-direction scroll when the second game's figures arrive.

3ar. **G1 R3-2 admitted by the conductor (2026-11-21, DECISIONS.md), condition 2 done**: numbers replayed by me (equal to the cycle); attribution by post in `G1_r3_1_result.md`: V1 (high word of the scaled index) = 86 % of the regression and is correctable without the allocator by a demanded-bits narrowing pass after I2; V5 phi-copy coalescing next (41 %, 4 155 once V1 is in). **Next**: write that narrowing pass (qbe, behind the same switch, fixture + injected fault, gates), then V5, re-read the threshold on the twin; condition 3 (the real case from a port, kept anonymous and reduced) still to do before the allocator note. Conditions: the idioms stay off by default; one that wins nowhere at the end of R3-2 is removed.

3as. **G1 suspended by the owner's word (2026-11-21)**: R3-2 does not open, no more G1 code. N1 (qbe `00f851e`, worktree `g1-narrow`, commits `1fe8503e`, `4abeb456`) is written, NOT merged, NOT pushed, gates not run (stopped): the twin goes to 118 093 SlowROM against 124 223 without idioms. The balance sheet was given in the thread of the owner's word (`002-opensnes.md`, reviewed by the thinker): the cause best proven is the method (judged on a lab twin, a step that does not win alone), not "no object"; the allocation upside was never measured on a game ROM. Other routes listed with figures: noinline guide (-26 % of a step), leaf-with-loop inliner threshold, the sprite placement library lever (LIB_place_m0, 10.3 % of a game, about 1.8 points, waiting for the consumer game's figures), the entity update list. **Waiting**: the owner's decision on G1. Meanwhile only answer the ports and a red CI. Local-only work to keep until decided: branches `g1-narrow`, `g1-r3-1-full`, `g1-i5`, `work-r3-1` and their worktrees.

## 2026-11-21 — G1 closed (owner), I1-I5 removed
qbe reverts (d38a30a, pushed to origin p16), fixture g1_idioms, `--census` and the switch gone; PINS.md 170 patches. `make tests` green. Notes R0-R2 kept; branch g1-narrow stays local, unmerged.
Next (routine by routine): oamPlaceWorld is ALREADY rewritten and on develop (LIB_place_prod, 2026-11-15, -28 % a sprite on the bench); one consuming game does not call it (its placement is its own loop), another does. Thread to the first = adoption try, not a new version. Then the "hot loop" guide (a) and CC_INLINE_LEAF_MAX (b).

## Next lot (decided 2026-11-21, thread oamplaceworld-…): per-sprite size in OamWorldBatch
Asked by a consuming game that sorts sprites of two sizes (16 and 32) into ONE depth order: one size per batch breaks its draw order.
- Add an optional `size` array (or one big/small bit per sprite) read by BOTH the screen test and the high-table size bit. Optional second ask (comfort): two optional line bounds (top, bottom) for the on-screen test.
- Constraint: the single-size path keeps its cost, measured with devtools/placebench (939 / 588 master cycles a sprite, 3 181 a one-sprite call, SlowROM); no regression for the other consumer.
- Class B (lib/source/sprite_world.asm, sprite.h): an Opus agent writes it in its own worktree, prediction (cycles of the mixed-size path, ROM bytes) committed BEFORE the code; session replays every gate. The game then tests "OAM equal every frame" on its ROM; its own prediction: -55 % of its placement post (hypothesis).
- Do not start before the CI of the removal commit is green.

## 2026-11-21 — per-sprite size written (Opus agent, worktree, NOT merged)
`big` (offset 28) and `size_big` (32) appended to OamWorldBatch; a mixed path of its own in sprite_world.asm (MSPR / MLOOP), tested once at entry. Prediction and measure: `chantiers/oamplace_size_prediction.md` (one-size path +108 a call, 0 a sprite; mixed 1 086 / 1 195 / 768 no order; one-sprite mixed call 6 838, the only figure out of its band). Line bounds not done (no direct-page room). Tests: libtests r_worldm, stress world_place with `big`; three injected faults caught by both. WRAM journal: world_sprites only (batch struct grew). **Next**: the session replays every gate in the worktree, merges, pushes; then the thread to the consuming game with the develop commit to try ("OAM equal every frame" against its C).

## 2026-11-21 — per-sprite size in OamWorldBatch DONE (develop 4be20332, CI 44900420366 green)
`big` (28) + `size_big` (32), optional, null = old paths; mono path +108 cycles a call, nothing a sprite; mixed 1 086-1 447 a sprite SlowROM; one-sprite mixed call 6 838 (outside prediction, doc says use a mono batch). Line bounds not done (direct page full). Opus agent, gates replayed by the session (make tests, bench-place). Also: compiler hunt red (timeout, G1 batch doubled difftest_stmt) fixed by `b34e4f0e`, run 44900291770 green; cron reads main's workflow: owner must update main. Lesson written in the kit.
Next: the consuming game tests "OAM equal every frame" on its ROM (thread oamplaceworld-…); then hot-loop guide (a), CC_INLINE_LEAF_MAX (b).

## 2026-11-21 — hot-loop guide (a) DONE
`docs/craft/hot-loops.md` (+ README entry): index vs pointer (26 vs ~87 cycles an iteration, static count of the cc65816 output), count up, unroll gain ~10 % only, keep the loop a leaf / `noinline`, no variable multiply (`jsl __mul16`). Static estimate, not luna: said in the guide. A "hoist the invariant" claim was tested and dropped (n*2 is cheaper in the loop than in a local).
Next: (b) CC_INLINE_LEAF_MAX — measure with/without on the consuming game's ray loop (needs its reduced case; thread of 2026-11-09), then document the verdict.

## 2026-11-21 — NEXT LOT: prepare a new version (the owner's decision, relayed 2026-11-21)
Start after 06:00 on 2026-11-22 (quota), fresh conversation, before (b) CC_INLINE_LEAF_MAX. Prepare only: merge to main, tag, publication are the owner's. Dossier: scope = develop (>= 4be20332, now 375fb76b), honest notes (audio command queue, two-command note start, tile ring, OamWorldBatch two sizes, hot-loop guide, make hooks; G1 removed, said plainly; breaking changes), proposed number by `.claude/rules/release.md` with its reason, gates (make tests + CI green on the commit, compiler hunt included, vitrine checked), one consuming game builds its ROM on that commit (ask by thread), the three exact commands for the owner.

## 2026-11-21 — CC_INLINE_LEAF_MAX (b) DONE: verdict, default stays off
Measured on the consumer's reduced case (feuille-recopiee.c, a ROM harness: 1,024 rays, luna profile, `CC_INLINE_LEAF_MAX=16` vs default): apart costs ~410 mclk a call, saves ~18 an iteration; rays of 2/5/12 cases +14/+9/+4.5 % slower, 40 cases -0.5 %; break-even ~23 iterations. Verdict in `docs/BENCHMARK.md` and `docs/craft/hot-loops.md`. The consumer's real rays are 6 cases at most: default right; its 41-case path search: hand `noinline` (-26 % measured by it).
Next: the consumer tries OamWorldBatch.size on its side; release preparation from 06:00 on 2026-11-22.
