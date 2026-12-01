# Dynamic sprite engine: slot bound and VBlank budget (2026-12-01)

The two open defects of `KNOWN_LIMITATIONS.md` (no VBlank budget in the NMI
hook, sixteen unchecked 32x32 slots), fixed in `lib/source/sprite_dynamic.asm`.
Measured with `make bench-slots` (`devtools/slotbench`) and a stress fixture.

## Prediction, written before any change

Design chosen before measuring (reasons below):

1. **Slots**: each draw routine refuses a sprite when its size has no slot left
   (32x32: 16 entries of `lkup32idT`/`lkup32idB`; 16x16: 64; 8x8: 128) or when
   the frame already has 128 OAM entries. A refused sprite is **not drawn**:
   no OAM entry, no queue entry, its refresh flag stays set, a public counter
   (`oam_dynamic_refused`) counts it.
2. **Budget**: the NMI hook sends queue entries in order while their cost
   (bytes plus a per-row overhead, in the unit of `vramQueueCost()`) fits a
   per-VBlank byte budget, default about four 32x32 frames on NTSC, more on
   PAL; the rest stays queued, same order, for the next VBlank. The queue
   becomes a ring (a head index), so nothing is moved inside the blank.

Expected from `make bench-slots`, NTSC:

| | before (expected RED) | after (expected GREEN) |
|---|---|---|
| dyn16 mix: vram_lost / oam_lost / lost_frames | about 22 000 / 76 000 / 185 (the 2026-10-31 note) | 0 / 0 / 0 |
| dyn18 mix: same | about 22 000 / 77 000 / 187 | 0 / 0 / 0 |
| dyn18 bad_strips | 8 (slots 17-18 never written where read) | 8, the same number for another reason: sprites 17-18 refused, not drawn; the first 16 sprites 0 |
| dyn burst: lost | non-zero | 0 |
| bench_drain_max (unsent run) mix | 3 | 5 or 6 (four frames a VBlank instead of seven, as the fixed rows at five: 5) |
| dyn_draw cycles per frame | 40 928 (dyn16) | about +2 000 (two compares a draw, 16 draws) |
| dyn_nmi cycles per frame | 19 547 | within about 1 000 of it: the same bytes over more VBlanks, no shift loop |
| worst NMI of a 7-frame VBlank | about 45 000 mclk of hook | about 26 000 at most |

PAL (`--force-region pal`, if luna and the bench allow it): 0 lost with the
larger default.

Examples: `dynamic_sprite` refreshes four 16x16 sprites every eighth frame
(about 1 300 bytes, under the budget): picture and manifests unchanged. The
WRAM oracle moves for the examples that link `sprite_dynamic` (new state
words in `.dynamic_sprite_state`). The NMI budget gate stays green: the empty
queue path is unchanged.

## Why a byte budget and not a scanline check

A scanline check (`vramQueueFlushUntil`'s way) adapts to PAL, to overscan and
to a late NMI, but it reads the vertical counter through SLHV ($2137), which
overwrites the H/V latch: the NMI's Super Scope read (step 7) would then read
the hook's line instead of the gun's. `vramQueueFlushUntil` states that cost
for a call the game chooses; a hook that runs in every NMI cannot impose it
on every game with a light gun. A fixed count of entries (the old seven)
treats an 8x8 frame (32 bytes) like a 32x32 one (512): a budget in bytes
does not. So: a byte budget, set by default from the region at init, which
the game may change (the policy is the game's, `partners.md` rule 3).

## Measured (luna v1.44.0, `make bench-slots`, frames 300-1323)

The design changed once after the prediction, before any measurement of the
bench: the end of frame's hide loop runs in the blank before the hook (about
760 master cycles a sprite hidden, measured with a memory trace), so the hook
subtracts 100 bytes a hidden sprite from its budget (`oamhidecost`).

Costs of one queue entry, measured with a memory trace of `$420B` (time
between DMA starts, the DMA included): 32x32 7 276 master cycles (four rows
of 1 620, 796 for the entry), 16x16 2 648, 8x8 1 344: 910, 331 and 168
bytes. The prediction's 884 / 366 / 190 were reckoned from instruction
counts; the constants are the measured ones. NTSC default 3 640 (four
32x32), PAL 11 890 (that plus 50 lines of 165 bytes).

NTSC, before (develop 9e900393) and after:

| | dyn16 mix | dyn18 mix | dyn16 burst | dyn18 burst |
|---|---|---|---|---|
| vram_lost before / after | 31 574 / **0** | 32 006 / **0** | 6 288 / **0** | 6 288 / **0** |
| oam_lost before / after | 76 160 / **0** | 77 248 / **0** | 17 408 / **0** | 17 408 / **0** |
| lost_frames before / after | 291 / **0** | 293 / **0** | 48 / **0** | 48 / **0** |
| bad_strips before / after | 1 / **0** | 9 (8 past 16) / 8 (8 past 16) | 2 / **0** | 10 (8 past 16) / 8 (8 past 16) |
| hid_past16 before / after | | 0 / **2** | | 0 / **2** |
| last safe line before / after | 261 / 255 | 261 / 255 | 261 / 255 | 261 / 255 |
| unsent run before / after | 3 / **12** | 3 / 7 | 2 / 3 | 2 / 3 |
| dyn_draw mclk/frame before / after | 28 846 / 32 199 | 32 168 / 33 385 | 26 823 / 29 961 | 30 177 / 31 402 |
| dyn_nmi mclk/frame before / after | 16 606 / 16 891 | 16 670 / 15 233 | 3 640 / 3 542 | 3 951 / 3 542 |
| worst frame (active_max) before / after | 137 184 / 128 252 | 142 224 / 130 028 | 107 400 / 104 844 | 115 304 / 111 204 |

The fixed-slot rows did not move (same code). dyn18's eight bad strips are
the two sprites past sixteen, which the engine no longer draws (hidden, two
of two): the bench reads their "slots" at tiles $100+, which the dynamic
engine never wrote, before or after.

Against the prediction:
- the RED figures: predicted from the 2026-10-31 note (22 016 VRAM bytes,
  185 frames), measured 31 574 and 291 on this tree and luna v1.44.0; OAM as
  predicted (76 160). The predicted dyn_draw / dyn_nmi bases (40 928 /
  19 547) were that note's sums with other columns; this bench's own columns
  read 28 846 / 16 606 before.
- the hook's worst VBlank: four 32x32 frames, 29 104 master cycles plus a
  preamble of about 1 000 (predicted "about 26 000 at most"); the hook ends
  near line 248, the OAM DMA at 249, the game's flush at 254-255, the blank
  at 261 (memory trace of the fixture).
- lost bytes, bad strips, PAL: as predicted (0, 0 on the sixteen, 0).
- dyn_draw: +3 353 mclk a frame on dyn16 mix (predicted about +2 000): the
  two bounds and the ring's tail, about 210 a draw.
- dyn_nmi: within 300 of before on dyn16 (predicted within 1 000).
- **the unsent run: 12 on dyn16 mix, predicted 5 or 6. Wrong.** Hypothesis,
  not measured (the duplicates were not counted): the fixed
  rows decide per slot (one push per slot, its latest frame); the dynamic
  engine queues a new entry each time a sprite's frame changes, even while
  its previous one waits, so a burst of changes queues frames that are sent
  and overwritten at once. With four frames a VBlank instead of seven, the
  stale ones cost more. Not a loss nor a disorder (FIFO, last one wins, 0
  bad strip), but a sprite waits behind its own stale frame: the next lot
  (proposed) is to coalesce, overwriting a waiting entry for the same VRAM
  slot instead of queueing a second one.

The fixed-slot loop held to four frames a VBlank (`fix16`, `BENCH_FRAMES` 4,
a scratch variant, not kept) has an unsent run of **7** on the same mix: four
frames instead of five explain 5 -> 7; the dynamic engine's 12 is 5 more,
which is what the hypothesis above predicts (not proven).

PAL (`run.py --region pal`, same ROMs), before and after: nothing lost on
either side (PAL's blank holds seven 32x32 frames); after, dyn16 / dyn18
lose 0, the first sixteen slots end right (dyn18: 8 bad strips, all past
sixteen, 2 hidden), unsent run 1 (3 before: thirteen frames a VBlank),
last safe write line 303 (blank to 311).

Fixture `testing/fixtures/stress/dyn_budget` (in `make tests`) against the
engine before the fix (the same main.c built with `-DDYN_BEFORE_FIX`, which
leaves the new counters unread): NTSC 27 241 VRAM bytes outside the blank,
r_bad 1, r_hid 0, r_oam 30; PAL 14 813 bytes, r_hid 0, r_oam 30. After: all
pass, NTSC and PAL.

## Baselines

- WRAM oracle: 3 of 66 moved (dynamic_sprite, platform_objects,
  rooftop_run, the three that link `sprite_dynamic`), as predicted. Each
  compared label by label with the build before, at frames 200 and 600:
  the new state words, `dynamic_flush_hook` (the code moved), `tcc__r2`,
  ROM pointers to moved animation data, and rooftop_run's OAM caught in the
  middle of its draws at the frame wrap (its draws are slower by the
  bounds); at every `WaitForVBlank()` of frames 64-204 its sprite count and
  OAM are the same. Re-captured, `WRAM_JOURNAL.md`.
- Nothing else moved: pictures 66/66, manifests 189/189 (the two new ones
  included), audio 9/9, NMI budget 12/12 (`oamDynamicNmiFlush` 296 mclk
  against 336, `oamVramQueueUpdate` 272 against 272: its empty path is the
  same code), VRAM DMA in blank 66/66.
- Beyond `make tests`: `make test-pal` green (corpus under PAL 64/66 OK,
  2 input-dependent; libtest 299/299), the fixture from random RAM (seed 3)
  green, corpus liveness and pictures from random RAM on seeds 7-73 green
  (one run of seed 73 reported 1 FAIL while `make tests` was removing the
  shared temporary folder at its end; rerun alone: 66/66. Hypothesis: the
  two runs shared `$OPENSNES_TMP`).

## Still open

- Coalescing: a sprite whose frame changes while its previous frame waits
  queues a second entry; overwriting the waiting entry for the same slot
  would shorten the wait (dyn16 mix: unsent run 12, against 7 for the fixed
  slots at the same four frames a VBlank). Proposed as its own lot.
- Under `OBJ_SIZE16_L64` / `OBJ_SIZE32_L64` a small dynamic sprite gets the
  large size bit (`silent_defects_log.md`): read in the code, not run.
- `docs/PERF.md` quotes `oamDynamicDraw` in rooftop_run as measured with
  0.49; the bounds add about 210 master cycles a draw (not re-measured there).
