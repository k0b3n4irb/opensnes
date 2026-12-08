---
paths:
  - "compiler/**/*"
  - "bin/cc65816"
---

# Compiler Rules

## Architecture

Three git submodules:
- `cproc/` — C11 frontend, parses C into QBE IR
- `qbe/` — Code generator with custom 65816 backend, emits .asm
- `wla-dx/` — WLA-DX assembler (wla-65816) and linker (wlalink)

The `bin/cc65816` driver (a compiled program since 2026-10-06, `compiler/cc65816/cc65816.c`; a bash script before) orchestrates the pipeline:
```
.c → cc -E → cproc → QBE IR → qbe w65816 → .asm → wla-65816 → .obj
```

The qbe w65816 backend emits WLA-DX syntax directly (`.db`, `.dw`, `.SECTION`)
— the historical sed post-transform is gone.

## Build

```bash
make compiler       # Build all three submodules
```

This is a Class A change — requires `make clean && make` + full test suite (luna) on ALL examples.

## Critical Constraints

- **Bank $00 ROM is code only** (since #127.3, v0.41.0): C const data is placed in the asset banks and every C read of it is a far read; `devtools/check_bank_reads.py` fails the link on a bank-blind read. The bank $00 free-space ratchet still guards the code bank.
- **Plain C RAM lives below $2000; `FAR` is the way above it** (since chantier B2): `sta.l $0000,x` reads bank $00, so a plain global sits in `$00:0000-$1FFF`; `FAR` objects go to `$7E:2000-$FFFF` with bank-honouring codegen.
- **Refused, never miscompiled**: variadic functions, struct parameters / returns / assignment by value, inline assembly, floating-point values computed at run time, 64-bit integers (`long long`) computed at run time (both since 2026-10-08: they compiled to 16- and 32-bit integer code until then; constants the compiler folds, `(int)(1.5 * 256)` or `-2147483648`, are not refused). cc65816 stops with a message naming the feature; `devtools/compiler-tests/cases/negative/` pins the refusal, `KNOWN_LIMITATIONS.md` (Type & ABI gotchas) gives the workaround.
- **LEFT-TO-RIGHT argument push**: cc65816 pushes function args left-to-right, NOT right-to-left like tcc816/PVSnesLib.
- **`volatile` is honoured** (since chantier A2, 2026-05-09): cproc tags volatile loads/stores with a `volat` IR keyword that QBE's loadopt/promote/gcm passes respect. The SDK still favours plain globals for NMI handshake patterns for cycle-cost equivalence, but user code can use `volatile` for MMIO without silent coalescing.
- **`unsigned int` = 2 bytes, `unsigned long` = 4 bytes** on this target (since chantier A1, 2026-05-08).
- **The IR means what upstream QBE says, at this target's widths** (since 2026-10-08): `w` is 16 bits, `l` is 32, and `jnz` tests a word whatever the class of its argument — cproc compares a 4-byte condition with zero first (`cnel`) and the backend folds that compare back into the branch. A fork-only rule the optimizer does not know (the old "jnz tests both halves of an `l` temp") is a miscompilation waiting for a copy propagation; QBE's folder computes at `T.wordsz`, and so does the width inference of `copy.c` (`defwidthle`, since 2026-10-08: it sized shifts at 32 bits and dropped the mask of `(v >> 15) & 1`). Any `32`, `31`, `64` or `63` left in a generic pass is upstream's word, to be read again for this target before the pass is trusted. Six defects of this family were found in a day by `testing/difftest.py`. The same holds inside the backend: a Kw temp standing where a Kl operand is expected is zero-extended and owns ONE slot word — every read of a high half goes through `emit_load_high` / `emitop2_high`, never through `slot + 1` by hand.
- **Phi moves are a parallel copy** (since 2026-10-08): `emitphimoves` orders the moves of an edge and breaks a cycle through `tcc__r10`. Emitted in list order they miscompiled `prev = cur; cur += d;` in any loop. `QBE_DBG_PHI=1` lists them. The two ways out of a conditional branch do not share the A-cache: `branch_fork()` before the branch, `branch_join()` at the `+` label.
- **A submodule commit is staged in the superproject before any `make`**: the `submodules` target runs `git submodule update`, which puts a committed-but-unstaged submodule back on the old pin (detached HEAD) and the build then uses the old compiler. Uncommitted edits survive; commits do not until `git add compiler/<name>`. **And `git stash` / `git stash pop` undoes that staging** (2026-10-09): `pop` restores the working tree, not the index, unless `--index` is given, so the submodule pointer comes back unstaged and the next `make` checks the old pin out. A whole final validation ran on the previous compiler that way and was caught only by `verify-toolchain`. Do not stash on a branch that has a staged submodule; copy the files you want to compare instead.
- **A function has at most 2048 temporaries** (since 2026-10-08; 256 before, unchecked): `MAX_ALLOC_TEMPS` sizes every per-temp table of the backend, and `w65816_check_temps` stops the build beyond it. A guard of the form `if (idx < MAX)` that silently skips is a miscompilation in waiting: refuse instead.
- **Passes that change the CFG run before `gvn`, on plain SSA** (since 2026-10-08): `threadjnz` (`cfg.c`) lets each predecessor of a block that only chooses (one phi, the `jnz` on it) take the decision itself. After `gvn` one definition stands for every equal value wherever it was first met, so a block cut off there can hold the only definition of a value still used — `gcm` then asserts (`b0 != NOBID`). And `gvn` itself infers from the shape of the CFG: its phi-to-condition rule (`phicopyref`) trusted a phi argument whose edge it had just folded away, and returned `y != 0` for `(y || K) && 1`. A new shape reaching `gvn` gets a differential hunt of ten thousand programs, not two hundred.
- **An indexed addressing mode adds an UNSIGNED 16-bit index** (since 2026-10-08): `sym,x` and `[tcc__r9],y` carry into the bank byte, so they equal the 24-bit sum only for an index in 0..65535. `mark_far_decomp` keeps them for an index proven non-negative (`idx_nonneg`: a zero extension or a Kw temp, through non-negative constants) or straight off a symbol with no offset; `(far_arr + 8)[-1]` read bank $7F for a month. Any new use of X or Y as an index (stage S4 and after) asks the same question first.
- **A near `sym[index]` is a far access to the emitter** (since 2026-10-08): `mark_near_indexed` runs first in `emitfn` and `is_far()` answers yes for a load or store whose address is `$sym + index` (`sym_idx_form`), so the access takes the B2 path and its `lda.l sym,x`. Everything keyed on `is_far()` — the dead-store rule for stores, the address-only analysis, `far_decomp_all` — therefore applies to it unchanged; a field through a pointer (`NEAR_PTR`, `lda.l N,x`) and any other address in a temp (`NEAR_DEREF`, `lda.l $000000,x`) entered the same way the same day, except for an address a 32-bit load goes through (that load reads the full 24-bit pointer, `lda [tcc__r9]`, and keeps to). X is remembered between accesses (`x_load`, `x_keeps`): every instruction that is not itself an X-indexed access drops it, so a new instruction never has to declare that it writes X. `QBE_NO_NEAR_INDEXED=1` turns it off for an A/B.
- **An immediate is as wide as the accumulator, and the compiler checks it** (since 2026-12-08, `emitload_adj` and `width_guard` in `emit.c`): a byte store leaves A at 8 bits for the next one (`Ostoreb`, `Oloadsb` and `Oloadub` are the only ops `emitins` does not enter at 16 bits), so anything a byte op emits before its own `rep` runs at the width the previous store left. `emitload` of a symbol's address there wrote `lda.w #sym` under `sep #$20` from 2026-02-08 (qbe `8f49c2f`) on: the CPU took `lda #lo` and ran the high byte as an opcode (`$00` a BRK, `$80` a BRA). It now writes `lda.b #<(sym+k)` (a constant: `lda #k`), the low byte being all a byte store keeps. `width_guard` reads the final text of every function: an `lda adc sbc cmp and ora eor bit` (or `ldx ldy cpx cpy`) immediate whose suffix, or else WLA-DX's width from `.ACCU` and the `sep` / `rep` it reads in order (it does not follow `plp`), differs from the CPU's width, or a block label or a branch to one reached at 8 bits, is an internal compiler error. A new emit path that prints `.w #` or `.b #` asks which width A has there; a new op exempted from the entry `rep` is a new window. `QBE_WIDTH_FAULT=1` is the provoked fault (the build must stop); `devtools/check_accu_width.py` reads every `.c.asm` of the corpus with the widths joined at each label (`make tests`); check `byte_imm`, fixture `testing/fixtures/compiler/byte_imm`.
- **`rep #$20` at function entry is kept wherever assembly could enter** (owner-level decision taken by the chief engineer on 2026-10-09, against item (b) of the plan): moving it to the caller for every function would have gained 3 cycles a call — under 1 % of the measured workloads — and added a silent failure, any assembly calling C in 8-bit mode. Only a function that is not exported and whose address is never used (`addrtaken()`, `main.c`: a data reference, or any code reference that is not a direct call's target) leaves it out. Anything that hands a C function to assembly does so through its address, so no new rule for hand-written assembly, and no lint, is needed.

## After Any Compiler Change

1. `make clean && make` — full rebuild (stale objects cause phantom bugs)
2. `make tests` — luna coverage + visual regression + probes
3. Present the triaged representative examples to the user (luna visual
   pass is the reference; interactive spot-check via `luna mcp` / luna GUI
   if needed — see docs/tutorials/debugging.md)
4. Check for regressions in code generation with compiler test patterns
5. `python3 testing/difftest.py --seeds 1-2000` and `python3 testing/difftest_stmt.py --seeds 1-2000` — the two differential tests beyond their gates (about a minute each)

## Width literals in cproc are ratcheted (since 2026-10-05)

`make lint-cproc-widths` (in `make lint`) lists every `'w'` / `'l'` /
`ILOADW` / `ISTOREW` / `ILOADL` / `ISTOREL` outside `qbetype()` in
`compiler/cproc/qbe.c` and fails on one that is not in
`devtools/cproc_width_sites.txt`. Those sites are where upstream's model
(`l` = 8 bytes) survives unless re-read for this target (`int` 2, `long`
4, pointer 4): `funccopy`'s chunk table, `zero()`, the bit-field
extraction and the cast scaling were each found by a consumer, one at a
time (compiler audit 2026-10-03, PF3). A new site is reviewed, then added
with `--update`; `testing/fixtures/compiler/d_quals` is where its
runtime effect gets a cell.
