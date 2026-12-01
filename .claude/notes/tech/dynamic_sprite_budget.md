# Dynamic sprite engine: slot bound and VBlank budget (2026-12-01)

**Coalescing measured and NOT integrated (2026-12-01).** The engine on develop
is the one of `8b34261e`: the sections below about coalescing describe two
designs that stay on the local branch `worktree-agent-aa73e12104c9eef60`
(`1fc74c1f` scan, `4196a7d2` constant time), never pushed. Reason: the gain is
one bench scene (dyn16 mix, unsent run 12 -> 7 VBlanks); the price is about
+500 to +600 master cycles on every frame queued under the budget, half the
frame rate for 64 x 16x16 all changing, 416 bytes of bank $7E. No partner
calls the module's draws (searched 2026-12-01). Reopen if a game shows the
stale-frame wait; a cap on frames taken per pass was not tried.
`devtools/slotbench/scale.py` is kept: run it before any change of the draws.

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

- Coalescing: measured by the lots below, not integrated (see the top).
- Under `OBJ_SIZE16_L64` / `OBJ_SIZE32_L64` a small dynamic sprite gets the
  large size bit (`silent_defects_log.md`): read in the code, not run.
- `docs/PERF.md` quotes `oamDynamicDraw` in rooftop_run as measured with
  0.49; the bounds add about 210 master cycles a draw (not re-measured there).

# Coalescing a waiting entry (2026-12-01, second lot)

## Measured first: do the duplicates explain the unsent run of 12?

Instrumented copy of the bench (scratch, not kept: `devtools/slotbench`
built by its own `run.py` functions, plus a C counter in the dyn loop
before the draws). For every sprite whose refresh flag is set, it scans the
real queue ring (`oamqueuehead`, `oamqueuenumber`, the entry's VRAM word at
+3) for a waiting entry with the same destination, and it runs two models
of the queue in C beside the engine, drained four entries a VBlank (the
NTSC budget, 3 640 / 910): `w` the engine as it is (one entry per change),
`v` with one entry per slot (a change for a slot already waiting adds
nothing). Same ROM timing as `make bench-slots`, frames 0-2300, luna v1.44.0.

| | entries queued | queued while one for the same slot waits | unsent run measured | model `w` | model `v` (coalesced) |
|---|---|---|---|---|---|
| dyn16 mix | 4 038 | **119** (2.9 %) | 12 | **12** | **7** |
| dyn16 burst | 512 | 0 | 3 | 3 | 3 |
| dyn18 mix | 3 600 | 61 (1.7 %) | 7 | 7 | 7 |
| dyn18 burst | 512 | 0 | 3 | 3 | 3 |

Model `w` reproduces the measured run exactly on all four rows, so the
model holds; with one entry per slot it gives 7 on dyn16 mix, the fixed
slots' figure at four frames a VBlank (7). The duplicates are few (3 %)
but they fall in the long bursts, where each one costs a quarter of a
VBlank to a slot that is already late. **The hypothesis is confirmed by
measurement: the 5-VBlank gap is the duplicates.** (dyn18 mix has fewer:
its sprites 17-18 are refused, so its changes spread over 16 slots
differently; its run is already 7.) The longest queue seen before a draw
pass: 15 entries (dyn16 mix), 12 (burst).

## Design

A draw with a new frame for a VRAM destination that already has an entry
waiting overwrites that entry's source (address, bank) in place: the entry
keeps its place in the queue, so a sprite that changes often is not pushed
back (no starvation) and the hook's order and budget are untouched.

- **Which entries are scanned.** Only those queued before this frame's
  draws: one slot is given once a frame (the counters only grow until the
  end of frame), so an entry of this frame never has the destination of a
  later draw of the same frame. The draw takes a snapshot (`oamqueueold` =
  `oamqueuenumber`) at its first refresh after `frame_count` moved, and
  scans min(snapshot, `oamqueuenumber`) bytes from the head. Nothing in the
  NMI changes (the hook's empty path is gated at 272 mclk + 10 %).
- **Sizes.** A match is the same destination word AND the same size type.
  Two sizes can share VRAM (16x16 on the large counter with 32x32 under
  OBJ_SIZE8_L16 and others, or areas set to overlap): an entry of another
  size queued after the match may cover part of the slot, and moving the
  new frame in front of it would let the older entry win. So the draw
  overwrites only when no entry of another size is queued after the match:
  among the scanned entries, and, for those of this frame, a mask of the
  sizes queued since the snapshot (`oamqueuetypes`). Otherwise it appends,
  as before (FIFO, the last one wins). The rule never depends on the
  snapshot being fresh: the unscanned entries are always a subset of those
  appended since it, whose sizes the mask holds.
- **NMI race.** The hook runs only when the main thread is in
  `WaitForVBlank()` (`crt0.asm`: `vblank_flag` tested before the hook; a lag
  frame skips it), so it never runs while a draw modifies the queue. A draw
  called from a lag callback (`nmiSetLag`) would race a main-thread draw:
  already so for the append (read-modify-write of `oamqueuenumber`), not
  changed by this lot.
- **Slot taken over.** If call order gives sprite Q the slot that sprite P
  queued a frame for, and Q has a new frame, it overwrites P's waiting
  entry: the slot holds Q's frame, which is what the OAM now shows there.
  A sprite moved by call order without a new frame shows the slot's old
  tiles: as before (documented on oamDynamicDraw()).
- `oamDynamicDrainQueue()` (the brief said oamDynamicWait, which does not
  exist) waits for `oamqueuenumber` = 0: a shorter queue drains sooner, no
  change in it. Metasprites go through the same three draws per
  sub-sprite: nothing apart.

## Prediction, written before changing the engine

| | before | predicted after |
|---|---|---|
| dyn16 mix unsent run | 12 | **7** (model `v`) |
| dyn18 mix unsent run | 7 | 7 |
| burst unsent run (dyn16, dyn18) | 3, 3 | 3, 3 (no duplicates) |
| vram_lost / oam_lost / lost_frames, all rows | 0 | 0 |
| bad_strips / bad_past16 / hid_past16 | 0 / - / -, dyn18 8 / 8 / 2 | unchanged |
| last safe line | 255 | 255 (the worst VBlank still sends four 32x32) |
| dyn_draw dyn16 mix | 32 199 mclk/frame | **+400 to +1 200**: the scan reads 2 618 old entries over the run (1.3 a frame, about 330 mclk each) plus about 25 CPU cycles of snapshot test per refresh draw (about 2 a frame), less the phx/plx it removes |
| dyn_draw dyn18 mix | 33 385 | +300 to +1 000 (1 600 entries scanned) |
| dyn_draw bursts | 29 961 / 31 402 | +0 to +300 (the queue is empty at each burst: no scan) |
| dyn_nmi dyn16 mix | 16 891 | **-200 to -600**: 112 fewer entries sent over the run (2.8 %) |
| dyn_nmi others | | within 200 (no duplicates on the bursts, 1.7 % on dyn18 mix) |
| active_max (worst frame) mix | 128 252 / 130 028 | up by at most the worst draw pass's scan: refresh draws x old entries x 330, unknown in advance; expected below +20 000 |
| fixed-slot rows | | unchanged (same code) |
| NMI path (`oamVramQueueUpdate`, `oamDynamicNmiFlush`) | 272 / 296 mclk | unchanged: no NMI code touched |
| RAM | | +10 bytes in `.dynamic_sprite_state` (five words: destination, end of scan, match, stamp, snapshot; the sizes mask takes the two unused bytes of `sprit_val0` / `sprit_val1`) |

PAL: the budget holds thirteen 32x32 frames, the queue rarely holds a
duplicate; unsent run 1 before, predicted 1. WRAM oracle: the three
examples that link `sprite_dynamic` move (state words), nothing else.

## Measured after the change (luna v1.44.0, `make bench-slots`, frames 300-1323)

The design moved twice after the prediction, both before the figures below:
- the overlap rule became a span test (`DYN_SPAN_*`: an entry of another
  size blocks the overwrite only if its rows can meet the new frame's), not
  "any other size after the match", which would have stopped all coalescing
  in a scene that mixes 8x8 and 32x32 in separate areas; the scan of this
  frame's entries happens only when this frame queued another size;
- a first build cost every draw without a new frame 2 CPU cycles (the queue
  code had pushed the short `beq` out of range and it became `bne` + `jmp`),
  +435 mclk a frame on the bursts: the upload is now out of line after the
  `rtl` (16x16 through a `jmp` within reach), so those draws take a short
  branch not taken, one cycle less than before; and while the queue holds
  one size (`oamqueuetypes` high byte) the scan compares destinations only.
  The figures are those of this final build.

NTSC, before (8b34261e) / after:

| | dyn16 mix | dyn18 mix | dyn16 burst | dyn18 burst |
|---|---|---|---|---|
| unsent run | 12 / **7** | 7 / 7 | 3 / 3 | 3 / 3 |
| vram_lost, oam_lost, lost_frames | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| bad_strips (bad_past16, hid_past16) | 0 / 0 | 8 (8, 2) / 8 (8, 2) | 0 / 0 | 8 (8, 2) / 8 (8, 2) |
| last safe line | 255 / 255 | 255 / 255 | 255 / 255 | 255 / 255 |
| dyn_draw mclk/frame | 32 199 / 33 772 (**+1 573**) | 33 385 / 34 652 (+1 267) | 29 961 / 29 983 (+22) | 31 402 / 31 416 (+14) |
| dyn_nmi mclk/frame | 16 891 / 16 438 (-453) | 15 233 / 14 993 (-240) | 3 542 / 3 542 | 3 542 / 3 542 |
| worst frame (active_max) | 128 252 / 152 660 (**+24 408**) | 130 028 / 150 108 (+20 080) | 104 844 / 113 228 (+8 384) | 111 204 / 119 596 (+8 392) |

Fixed-slot rows: identical to the digit. The instrumented copy on the new
engine: 112 overwrites on dyn16 mix (4 038 frames asked, 3 926 entries
queued, exactly model `v`), 61 on dyn18 mix, 0 on the bursts; longest queue
before a draw pass 12 (15 before).

PAL (`run.py --region pal`): unsent run 1 / 1 on every dyn row (as
predicted), nothing lost, last safe line 303; dyn_draw dyn16 mix 32 200 /
33 281, bursts +21 / +15; dyn_nmi unchanged within 2 (PAL's budget sends
everything a frame asks, so nothing waits long enough to be overwritten
often); active_max dyn16 mix 139 200 / 142 088.

Against the prediction:
- unsent run, losses, strips, last line, fixed rows, PAL: as predicted.
- dyn_nmi: dyn16 mix -453 (predicted -200 to -600); dyn18 mix -240
  (predicted within 200: 40 past it; 1.7 % fewer entries sent, which is
  what the model said, the bound was too tight).
- **dyn_draw on the mix rows: +1 573 and +1 267, predicted +400 to +1 200
  and +300 to +1 000. Wrong.** The scan cost was about right; the fixed cost
  of a draw with a new frame was not: about 520 mclk (the burst rows, 16 such
  draws and no scan: +8 384 on the worst frame), not the 25 CPU cycles
  assumed: the snapshot test, the size bookkeeping, the destination kept in
  RAM, the jump out of line and back.
- **active_max on the mix rows: +24 408 and +20 080, predicted below
  +20 000. Wrong** for dyn16 (the worst tick: many draws with a new frame,
  each scanning the frames left from the tick before).
- bursts' dyn_draw: +22 / +14, within the predicted +0 to +300 (the first
  build, before the out-of-line upload, was +435: outside it).
- RAM: +14 bytes, predicted +10 (two more words: the end of the new
  frame's VRAM and the span of the entry compared).
- NMI code: untouched, as predicted (`oamVramQueueUpdate`,
  `oamDynamicNmiFlush` are the same bytes).

Fixture `testing/fixtures/stress/dyn_coalesce` (in `make tests`, NTSC and
PAL manifests). On the engine before (8b34261e), same main.c: r_qmax 128,
r_tail 34 (PAL 10), r_q8 74, r_qtake 1, every other value equal (r_bad 0,
r_ovl 0, r_bad8 0, r_take 0, nothing outside the blank): FAIL, NTSC and
PAL. After: 16, 3 (PAL 1), 43, 0: PASS. Negative control: the engine with
its span test taken out (an overwrite whatever follows) fails r_ovl = 2,
the two rows of the 32x32 slot that the 16x16 frame queued after it then
wins (and r_q8 = 42).

Baselines: the WRAM oracle moved for the three examples that link
`sprite_dynamic` (as predicted), each compared label by label with the
build before at frames 50-600 (`WRAM_JOURNAL.md`, three lines): the new
state words, `dynamic_flush_hook` (code 3 bytes further), `tcc__r2`
scratch; in rooftop_run the clip pointers (the same arrays at their new
addresses, the C `.data` sections placed again) and `spc1`, the snesmod
scratch holding the H-blank flag where its process loop ends (another dot:
the draws with a new frame are slower). Nothing else moved: pictures
66/66, manifests 191/191 (the two new ones included), audio 9/9, NMI
budget 12/12 (`oamDynamicNmiFlush` 296, `oamVramQueueUpdate` 272: the same
as before), VRAM DMA in blank 66/66.

# Coalescing, third lot: the scan is O(queue) per draw (review, 2026-12-01)

The review asked what the scan costs past 16-18 sprites. Measured with a
new bench variant, `devtools/slotbench/scale.py` (scale.c: N sprites of
each size, every one given a new frame every frame, or half of them; each
scene also built with no new frame, `still`, to isolate the upload).
Frames 300-600, NTSC, luna v1.44.0. `pass` = draw-pass mclk per main-loop
turn; `ticks` = turns per frame (1.00: no frame lost); `taken` = new frames a
pass takes (a draw leaves its refresh flag set while the queue is full);
`per taken` = (pass - still pass) / taken.

| scene | engine | pass | ticks | asked / taken a pass | per taken |
|---|---|---|---|---|---|
| 64 x 16x16 | 8b34261e | 153 232 | 1.00 | 64 / 10 | 2 140 |
| | 1fc74c1f (scan) | 1 344 078 | **0.20** | 64 / 64 | **18 947** |
| 128 x 8x8 | 8b34261e | 273 128 | 0.50 | 128 / 21 | 1 966 |
| | 1fc74c1f | 4 604 878 | **0.07** | 128 / 121 | **36 118** |
| 16 x 32x32 + 64 x 16x16 | 8b34261e | 176 949 | 0.50 | 80 / 4 | 3 863 |
| | 1fc74c1f | 3 174 333 | **0.10** | 80 / 80 | **37 667** |
| 32 x 16x16, half a frame | 8b34261e | 81 572 | 1.00 | 16 / 10 | 1 565 |
| | 1fc74c1f | 175 819 | 1.00 | 16 / 16 | 6 884 |
| 16 x 32x32 | 8b34261e | 36 367 | 1.00 | 16 / 4 | 1 687 |
| | 1fc74c1f | 116 691 | 1.00 | 16 / 16 | 5 446 |

(128 x 8x8 and the mixed scene lose every other frame even without new
frames: their `still` pass, bench loops apart, is already near a frame.)
The regression is material: up to 19 times the old cost of a taken frame,
and the game at a fifth to a fourteenth of its speed. The scan goes.

## Design: a constant-time lookup

- Each slot remembers the byte offset of the last entry queued for it:
  three word tables in bank $7E above $2000 (`oamqueuelast32` 16,
  `oamqueuelast16` 64, `oamqueuelast8` 128 entries: 416 bytes of far RAM,
  none in the $0000-$1FFF band), indexed by the slot (the draw already holds
  slot * 2 in X for its VRAM table). An append writes it.
- A draw with a new frame reads its slot's offset and overwrites that entry
  when (a) the offset is inside the waiting window (head to head + number,
  across the ring's end), and (b) the entry there has this destination. One
  size never shares a destination with another unless their VRAM areas
  overlap, and one slot is one destination, so (b) proves it is the slot's
  own waiting entry even after the ring reused the place (then the
  destination differs and the draw appends).
- Sizes: at init the engine computes, for each size, which other sizes'
  VRAM areas can meet its own (bases `spr0addrgfx`, `spr16addrgfx`,
  `spr1addrgfx`; extents $1000 for 32x32 and 16x16, $800 for 8x8, from the
  slot tables). `oamqueuetypes` holds the sizes queued since a draw last
  found the queue empty. A size that can share our VRAM queued there: append
  (the old engine's order, the last frame wins), no lookup. In the default
  OBJ_SIZE16_L32 the 32x32 and 16x16 areas are disjoint: both coalesce.
- The queue-full test moves after the lookup: a full queue still takes an
  overwrite (it adds nothing); only an append needs room.
- Removed: the scan, its snapshot (`frame_count` stamp) and five state words.

## Prediction, written before changing the code

- Per taken frame: at most about +500 mclk over 8b34261e in every scene, mixed
  sizes included, whatever the queue's length (the lookup is a fixed
  sequence of about 40 CPU cycles; the append adds the table store and the
  sizes mask to the old append).
- `scale.py`, against 8b34261e: per taken 64x16 2 140 -> 2 300-2 700;
  128x8 1 966 -> 2 100-2 500; mixed 3 863 -> 3 900-4 400; 32x16half
  1 565 -> 1 700-2 100; 16x32 1 687 -> 1 800-2 200. Ticks: 64x16 1.00 (its
  pass takes all 64 frames: about 131 000 + 64 x 2 500 = 290 000 mclk, under
  a frame); 128x8 and mixed 0.50 as before (their still pass is the
  limit); the others 1.00. Every scene takes every frame it asks (no full
  queue: at most one entry a slot).
- `make bench-slots` NTSC: dyn16 mix unsent run 7 (same coalescing on that
  scene: one size); dyn_draw dyn16 mix 32 199 -> +300 to +800 (about two
  frames taken a frame, a cycle saved on each of the sixteen other draws);
  bursts within +200 of 8b34261e; worst frame within +10 000; dyn_nmi as
  1fc74c1f (-453 / -240); losses 0; fixed rows unchanged. PAL: run 1.
- dyn_coalesce fixture: unchanged values (r_qmax 16, r_tail 3 / 1, r_q8 43,
  r_qtake 0, r_ovl 0). r_q8's case mixes 8x8 (small area $1000) with
  32x32 and 16x16 on the large area under OBJ_SIZE8_L16: disjoint from 8x8,
  so the 8x8 frames still coalesce; the 32x32 frame waiting ahead of the
  16x16 one (same area) appends: r_ovl 0.
- RAM against 8b34261e: +10 bytes in the $0000-$1FFF band (destination,
  slot, three clash words; the sizes mask reuses `sprit_val0/1`), +416 in
  bank $7E above $2000. NMI code untouched.

## Measured, constant-time lookup (luna v1.44.0)

One change after the prediction, before these figures: an overwrite jumps
past the destination and size stores (they are already right) and the
queue stores use `.w` (DB $7E); the first build of the lookup measured
64x16 1 671 / 128x8 1 530 / mixed 1 619 / 32x16half 1 847 / 16x32 1 555
per taken frame. Two scenes were added to `scale.py`, under the NTSC
budget, where both engines take every frame asked (the queue is empty at
each pass): the plain cost of queueing one frame, old against new.

`scale.py`, NTSC, frames 300-600, 8b34261e / final:

| scene | pass | ticks | taken a pass | per taken |
|---|---|---|---|---|
| 64 x 16x16 | 153 232 / 228 625 | 1.00 / **0.50** | 10 / 64 | 2 140 / 1 518 |
| 128 x 8x8 | 273 128 / 407 634 | 0.50 / **0.33** | 21 / 128 | 1 966 / 1 380 |
| 16 x 32x32 + 64 x 16x16 | 176 949 / 277 123 | 0.50 / 0.50 | 4 / 80 | 3 863 / 1 452 |
| 32 x 16x16, half | 81 572 / 94 409 | 1.00 / 1.00 | 10 / 16 | 1 565 / 1 796 |
| 16 x 32x32 | 36 367 / 52 271 | 1.00 / 1.00 | 4 / 16 | 1 687 / 1 419 |
| 8 x 16x16 (under budget) | 27 552 / 32 264 | 1.00 / 1.00 | 8 / 8 | **1 384 / 1 979** |
| 4 x 32x32 (under budget) | 12 488 / 14 464 | 1.00 / 1.00 | 4 / 4 | **1 264 / 1 764** |

Against 1fc74c1f (the scan): 64x16 0.20 -> 0.50 ticks, 128x8 0.07 -> 0.33,
mixed 0.10 -> 0.50; per taken 18 947 -> 1 518, 36 118 -> 1 380, 37 667 ->
1 452. The lookup does not depend on the queue's length: per taken frame it
stays within 1 380-1 980 mclk in every scene, mixed sizes included.

Reading it:
- **Queueing a new frame costs about +500 to +600 mclk more than the old
  engine's append** (the two scenes under budget, where the comparison is
  exact: +595 for 16x16, +500 for 32x32). Predicted "at most about +500":
  **wrong by up to 95**. It is the bookkeeping the old append did not have:
  the slot's table entry written, the sizes mask, the empty and clash
  tests, the destination kept in RAM, the out-of-line jumps.
- An overwrite (a slot already waiting) costs less than the old append:
  the saturated scenes' per taken frame is below 8b34261e's (1 380-1 520
  against 1 966-3 863; those old figures carry the cost of the draws the
  full queue refused, so they are upper bounds).
- **Ticks: where the queue saturates, the new engine does more work per
  pass, and 64x16 runs at 0.50 instead of 1.00, 128x8 at 0.33 instead of
  0.50. Predicted 1.00 and 0.50: wrong.** The old engine refused a new
  frame while 128 entries waited (10 or 21 frames taken a pass, the rest
  tried again later, a cheap test each); the new one never fills (one entry
  a slot) and takes all 64 or 128 frames every pass, most of them
  overwritten again before the NMI sends them. That work buys no picture:
  the NMI sends 10 (16x16) or 21 (8x8) frames a VBlank in both engines.
  The mixed scene, already at 0.50 with no new frame at all, stays 0.50.
- Every frame asked is taken in every scene (no full queue), as predicted.

`make bench-slots`, NTSC, 8b34261e / final: dyn16 mix unsent run 12 / **7**;
dyn18 mix 7 / 7; bursts 3 / 3; nothing lost, strips and last line as before;
dyn_draw dyn16 mix 32 199 / 33 264 (+1 065; predicted +300 to +800: wrong),
dyn18 mix 33 385 / 34 313 (+928), bursts 29 961 / 29 993 (+32), 31 402 /
31 424 (+22); dyn_nmi -454 / -239 (as 1fc74c1f); worst frame dyn16 mix
128 252 / 135 388 (+7 136), bursts +8 968 / +8 988 (predicted within
+10 000: right). PAL: run 1, nothing lost; dyn_draw dyn16 mix 32 200 /
33 296.

dyn_coalesce: same values, NTSC and PAL (r_qmax 16, r_tail 3 / 1, r_q8 43,
r_qtake 0, r_ovl 0). Negative control: the clash test taken out (`and.w
clash` replaced by 0): r_ovl 2, r_q8 42: FAIL.

RAM against 8b34261e: +10 bytes in $0000-$1FFF (as predicted), +416 in
bank $7E above $2000.

What remains: the per-refresh bound is constant (about 1 400-2 000 mclk
a frame queued, all sizes, any queue length) but about +500 to +600 above
the old append; and under saturation the engine takes every frame asked,
so a scene asking more new frames than the NMI can send pays for frames
that are overwritten before they leave (64 x 16x16: half the frame rate).
A cap on frames taken per pass would give that back, at the price of
policy in the engine: not done, the decision is the reviewer's.
