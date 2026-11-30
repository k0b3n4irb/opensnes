# Lot A — a value tested by a mask stays in A (`and #k` -> `bit #k`), and what A and the flags hold is known across `sep`/`rep` and `jmp`

Asked by a partner port (a display sort whose per-entity cost was high), measured on the generic bench it
handed over (`sortbench`: 100 entity slots, 17 active, rank placement, insertion sort, clip; two builds of
the same algorithm, `tour_u8` with the small fields in `FAR u8`, `tour_u16` all `FAR u16`). Pair: Opus
writes, measures and validates; no Fable call. Class A.

## Before the code: the count (step 1, develop 5bbb15ac, luna 1.44.0)

Method: the bench's objects re-assembled with `wla-65816 -i`, relinked with `wlalink -i -S -A` (ROM
byte-identical to the measured one); the list file gives every instruction's address; a `.sym` with one
label per instruction of the two functions folds `luna profile` per instruction (`instructions` = its
execution count, `mclk - idle` its cost). The per-instruction sums equal the bench's figures exactly
(148 499 / 5 517 and 144 048 / 5 338 per tour). Each candidate change was then applied BY HAND to a copy of
the assembly, exactly as a rule would write it, re-assembled, checked against the bench's Python model and
profiled again.

The largest cost the bench shows that no rule touches: a value tested by `and #k / beq` is destroyed by the
`and`, so the next block reloads it from its slot (pass 1 of the sort runs 100 times a tour):

    lda.l w_flags,x / sta.b T / and.w #1 / beq F / (T:) lda.b T / ... / (F:) lda.b T / and.w #128

`bit #k` sets Z as `and #k` does and leaves A alone; `peephole_xflow` then knows A = T on every way in and
drops both reloads, and `peephole_slotdead` the store nobody reads any more. Three rules:

| Rule | Where (`compiler/qbe/w65816/emit.c`) | What |
|---|---|---|
| (i) | the block loop's branch fusions, `emitjmp` | `and x, K` (16-bit, K a constant) whose only use is this block's `jnz`: `lda x / bit.w #K / bne|beq`, A keeps x |
| (ii) | `peephole_xflow` | `sep #$20` / `rep #$20` (and `#$10`, `#$30`) do not change A: the slot A equals is kept across them (an 8-bit `lda` or any line writing A still forgets it) |
| (iii) | `pp_nz_dead_after` | an unconditional `jmp @L` is followed to L, and a `sep`/`rep` whose operand has neither N nor Z passes |

### Prediction (written before the code)

Measured by hand-applied variants of the bench's assembly (all checked against the model):

| Variant | `tour_u16` mclk/tour | `tour_u8` mclk/tour |
|---|--:|--:|
| develop 5bbb15ac | 144 048 | 148 499 |
| (i) alone, with today's xflow | 139 841 (-2.92 %) | 148 149 (-0.24 %) |
| (i) + the stores slotdead then drops + (ii) | 136 193 (-5.45 %) | 140 855 (-5.15 %) |
| + (iii) (the sort's `sta T / ldx U / lda T`) | **133 226 (-7.51 %)** | **137 887 (-7.15 %)** |

Corpus (static, `*.c.asm` of develop): 307 `and #k ; beq/bne` sites in the examples, 36 in the libtests
fixtures, 432 in the library's C; in 80 of the examples' (0 fixtures, 40 library) a successor opens with
the reload of the slot A held before the `and` (the load (i) lets xflow remove, 2 bytes each). The
`sta T / ldx U / lda T` form (iii): 5 examples, 7 fixtures, 32 library.

### Stop line (frozen before the code)

sortbench at least -4 % on EACH of the two tours; no example larger; each rule alone (its switch) brings at
least 0.5 % on one of the two tours, or it is withdrawn.

## Result

### What the prediction got wrong, found by the first build

The first build of the three rules gave nothing on `tour_u16` and +3.0 % on `tour_u8`. Two causes, both errors of
the step-1 simulation, which had removed by hand the reloads `peephole_xflow` "would" remove:

1. **`peephole_xflow` leaves any function holding an instruction on a `+` line** (`+<tab>lda.w #1`, the 0 / 1 a
   materialised compare writes: `goto leave`). Both bench functions have one (the inlined clip's `rest != 0`), so the
   A-flow analysis never ran on them. 43 of the 1 730 functions of the examples and libtests are in that case.
   Hence a fourth rule, **(iv)**, its own switch, its own fault: the line is read as the label and the instruction it
   is; it is never removed (the removals take tab lines only).
2. **`pp_nz_dead_after` did not know `bit`**: `lda S / bit.w #128 / bne` kept its load, `bit #imm` setting Z and not
   N. (iii) was widened inside its own switch: `bit #imm` sets Z and the walk goes on for N alone; once Z is not
   asked, a branch that reads no N (beq bne bcc bcs bvc bvs) asks N dead at its target too (depth 2), and an
   anonymous label line is walked through like a block label.

Three corrections on the way, each found by a measurement or a gate:

- (ii) first did nothing: once `sep` / `rep` kept A, the `else if` chain fell to the `keeps_a` list, where `sep` is
  not, and forgot A all the same. Fixed in place.
- (i) refused for a value coloured X or Y: `txa / and` is part of the colour's proof, and on `tour_u8` the refused
  colour put the rank counter back in memory (+3 % alone).
- (i) taken only for a value read again (`temp_use_count >= 2`): a byte read only by its test lost the merge of
  `and.w #$00FF / and.w #K` into one mask (`and_and`), +1 instruction in five files; no file grows since.

### Sortbench, per rule (luna 1.44.0, the bench's own `bench.py`, the model's check green in every row)

| Build | `tour_u8` mclk / instr | `tour_u16` mclk / instr |
|---|--:|--:|
| develop 5bbb15ac = all four off | 148 499 / 5 517 | 144 048 / 5 338 |
| **lot A, all four on** | **135 471 / 5 122 (-8.77 %)** | **132 501 / 4 988 (-8.02 %)** |
| without (i) `QBE_NO_AND_BIT=1` | 142 766 (the rule brings 4.91 %) | 140 355 (5.45 %) |
| without (ii) `QBE_NO_XFLOW_WIDTH=1` | 142 483 (4.72 %) | 132 500 (0.00 %) |
| without (iii) `QBE_NO_NZ_FOLLOW=1` | 140 762 (3.56 %) | 135 468 (2.06 %) |
| without (iv) `QBE_NO_XFLOW_PLUS=1` | 145 181 (6.54 %) | 141 079 (5.95 %) |
| (i) alone | 148 499 (0) | 144 048 (0) |
| (ii) alone | 148 499 (0) | 144 048 (0) |
| (iii) alone | 145 181 (-2.24 %) | 141 079 (-2.06 %) |
| (iv) alone | 147 774 (-0.49 %) | 143 323 (-0.50 %) |

The stop line holds: both tours below -4 %; every rule brings more than 0.5 % on one tour by its switch. Alone,
(i) and (ii) give nothing: what they feed is xflow, which (iv) lets run on these functions; (ii) gives nothing on
`tour_u16`, which has no byte store.

### The corpus, before / after (`*.c.asm` of the same tree, `.sym` sections)

| | files changed | instructions | `bit.w #` sites | bytes of `.text.*` | larger |
|---|--:|--:|--:|--:|--:|
| examples (79 files, 66 ROMs) | 44 | 37 008 -> 36 869 (-139) | 154 | 224 518 -> 223 356 (-1 162) | none |
| libtests fixtures (15) | 3 | 12 768 -> 12 750 (-18) | 3 | 72 913 -> 72 735 (-178) | none |
| library C (108 files) | 60 | 56 668 -> 56 460 (-208) | 108 | | |

The most changed: rooftop_run -24 instructions, world_sprites -17, sprite_swarm and breakout -11, the audio
module -17 in each of the four library builds.

### Proof

- The four switches off and `QBE_LOTA_COUNT=1` give the 5bbb15ac text byte for byte (sortbench).
- Compiler checks `lota_and_bit` and its four twins `lota_*_off` (one per switch); five older checks that pin
  a shape the rules change set the switch (`test_phi_*`, `test_ssa_loop_complex`: (i); `test_loops`: (ii)).
- `difftest.py`: four pins (a mask test with the value read on both ways, a byte's, a 32-bit one, a mask whose
  result is used again). `difftest_stmt.py`: five (`p18` to `p22`), the values a host compiler's, each written to
  reach its rule and idempotent.
- Faults seen red: `QBE_LOTA_FAULT=i` (compiler check `reused`, `difftest_stmt` p19), `=ii` (`difftest_stmt`
  p20: a constant byte stored under `sep` after the value), `=iii` (`difftest_stmt` pinned), `=iv` (compiler check
  `with_bool` only: every shape the emitter writes on a `+` line writes A on both ways, so no binding error the
  analysis can make changes a value; the static check is its guard).
- `diff_corpus` 66/66 MATCH at offset 0; the gates of `make tests` are in the commit.

### Found on the way, outside the lot

The WRAM drift of `map_scroll` includes 3 bytes of the metatile buffer: `mapLoad` copies `MAP_MAXMTILES*4*2`
(4 096) bytes by DMA from the caller's table whatever its size; `rooftops_tiledef` has 1 604, so the DMA reads what
the linker put after it (code here, which got shorter) and, past `$87:FFFF`, the WRAM mirror at `$87:0000`. A
library defect older than the lot, harmless on screen, to be fixed in the map engine (a size argument, or the
table's end).

### Review before closing (2026-11-30)

The diff of `emit.c` was contested by a second reader (reading and a comparison of the assembly with each switch on
95 C files; nothing run on luna): no fault found. Two latent doubts, both without effect today, to close in the next
compiler lot that touches these functions:

1. `nz_branch_target` knows only the bare `+` as a target, while `peephole_xflow` also counts `+<tab>instruction`. A
   `bxx +` whose real target is such a line is checked against a later `+`. Harmless because every such line sets N
   and Z; to align before a `+` line ever carries anything but a load.
2. The `setsnz` list of `peephole_entry` still counts `bit` as setting N and Z; rule (i) emits an immediate `bit`,
   which sets Z only. `lda S / bit.w #K / bxx` could lose its `lda` with N stale; no reader of N follows one today.

Replayed before the push, on the commit rebased onto the develop of that day: `make clean && make`, `make lint`,
`make tests`, `diff_corpus` 66/66, both differential tests on seeds 1-2000. The rows of `gapbench` that went down
(`probe`, `sprites`) are not yet written into `baseline.json`.
