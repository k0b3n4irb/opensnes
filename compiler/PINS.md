# Compiler Toolchain Pins

This file is the **source of truth** for which commit of each compiler submodule
the OpenSNES SDK is built against. Advancing a submodule pointer requires
updating this file in the same commit. `make verify-toolchain` enforces it,
and CI runs the check before every build.

## Why this exists

The audit (`~/opensnes_audit_2026-04-26.md` §2.1) flagged that the three
compiler submodules float on upstream without rationale:

> Si un commit upstream casse silencieusement la codegen 65816 (déjà arrivé :
> `mktype()` UB, struct init, signed promotion — corrigés *après* avoir cassé
> des ROMs), il n'y a aucun buffer.

A `git submodule update --remote` would silently advance any of them past the
point where the test suite is known to pass. The pin table below names
exactly which commit each submodule must be at for the SDK to be considered
"green". Anyone running `make verify-toolchain` gets a hard failure if drift
is detected.

## Pinned commits

The block between the BEGIN/END markers is parsed by
`devtools/verify_toolchain.py`. Format: `| path | sha | source |`. Do not
reformat without updating the script.

<!-- BEGIN PINS -->
| path | sha | source |
|------|-----|--------|
| compiler/cproc | 7b62ab69095c7d1b70824888ae50d1b3522eff58 | github.com/k0b3n4irb/cproc:feat/b2-far-qualifier |
| compiler/qbe | 8270531d2407f437a65d37c3d858fbc7acb3a60f | github.com/k0b3n4irb/qbe:p16 |
| compiler/wla-dx | 08c7bcfc42d360d1c5e83f360a07a292bcf6bb5d | github.com/k0b3n4irb/wla-dx:opensnes/linkfile-long-lines (v10.7 + 10) |
<!-- END PINS -->

## Local patches carried on top of upstream

These commits exist only on the OpenSNES forks and must survive any sync
with upstream. Listed newest-first.

Each heading's count is `git rev-list --count <base>..HEAD` in the
submodule, and `devtools/verify_toolchain.py` fails when it is not (a
shallow clone skips the check with a note). Update the number in the
commit that moves the pin.

### compiler/cproc — 52 patches since upstream merge-base 7051114

```
7b62ab6 qbe: a switch leaf is tested for equality alone — `casesearch` emits `jnz eq, case, default` for a node with no child, whose `<` test sent both ways to the default; compares repeated across one branch 47 -> 30 on the examples and the library, -127 bytes of C code (2026-12-11)
18eecca attr: noinline reaches QBE as a linkage keyword — `__attribute__((noinline))` / `[[gnu::noinline]]` was skipped like any unknown hint and a one-site static marked noinline was absorbed all the same; kept per declarator (a parameter's or a member's is not the function's), merged across declarations, emitted before `function`; ignored on an object, as GCC does (I1 S3, 2026-11-14)
82e1c1d attr: GNU attributes whose omission changes the program are refused — `mode`, `vector_size`, `ext_vector_type`, `alias`, `cleanup`, `section`, `noinit`, `persistent`, `ms_struct`, `scalar_storage_order` were skipped like any unknown attribute: `sizeof` of a `mode(QI)` type was 2, of a `vector_size(8)` type 2; the message names the attribute and why, in every spelling (`__mode__`, `[[gnu::mode]]`); weak, ifunc, may_alias, noreturn, naked, transparent_union stay skipped (harmless or a loud link error) (gcc.c-torture 20020108-1, scal-to-vec2, 2026-11-09)
d337fd5 expr: an address above `$FFFF` cast to a plain pointer is refused — `(u8 *)0x708040` kept its bank only at a constant index, `p[i]` went to bank $00; a `__far` or `const` pointee, a function pointer and a negative sentinel pass; the value of `(u8 *)(BASE + 0x40 * n)` is computed without folding the tree (STRUCTURAL_DEFECTS A10, 2026-10-25)
075fa2c qbe: a whole-object copy carries the access flags of both sides — `r = kl;` from a named `static const` struct, an element of a const array of structs, a const union, a local initialised from a const object read bank $00 (refused at link); a volatile source lost `volat` (audit 04-2, 2026-10-17)
b5ad29e decl: a variable-length array is refused — every local has a fixed frame slot on w65816, so `u16 a[n];` (or a `const` variable as the length) compiled into a pointer to 2 bytes the callee wrote past; the driver defines `__STDC_NO_VLA__` (audit 04-1, 2026-10-17)
8c97293 qbe: Avoid redundant leaf ceq in switch (v2) — a case whose neighbours are the values just below and above needs no compare: `switch` workload -3.1 %, `state` -2.7 % (upstream 863e1e7, cherry-picked 2026-10-11)
7e6a4e5 expr: a string literal is const char[] — handed to a plain `char *` it was read from the wrong bank in silence, and `"abc"[i]` was read bank-blind; a store to a literal is refused (2026-10-11)
1071b97 expr: *"a" is the first character — the *& collapse skips string literals; it stopped on "unimplemented expression" (upstream 482c69c + d30bfcc, adapted, 2026-10-11)
9877cd2 expr: Use exprassign to check for invalid assignment — `int y; y = a_struct;` stopped on "internal error; unsupported conversion" (upstream 2a70719, cherry-picked 2026-10-11)
4e8eb9c Disallow qualifiers in nested array types — `int a[const 3][const 4]` was accepted (upstream ac51461, cherry-picked 2026-10-11)
f8483cd decl: Error out if 'restrict' is used in non-pointer, non-array types — `int restrict r;` was accepted (upstream 007035e, cherry-picked 2026-10-11)
d082fc0 Add error for initialization of flexible array members — it stopped on an assertion in emitdata (upstream 3fcb352, cherry-picked 2026-10-11)
9ff8eb3 stmt: Fix error message for incorrect token after `for` — the message said "while" (upstream 96367c3, cherry-picked 2026-10-11)
b2e4205 expr: a hex escape stops at the first non-hex character — hexval took a to z for digits: "\x7Fw" was one wrong byte and the w was gone (a defect of upstream's 19b6342 of 2026-04-24, which upstream fixed in 7e9a684 on 2026-05-02; our merge-base is between the two — 2026-10-11)
63ad4e9 expr: a conditional's result has the conditional's type, bit-field or not — `b3 - (3 ? bf.b2 : u)` was computed signed (difftest_stmt seed 103247, 2026-10-09)
dbc4f9f qbe: 64-bit integers are refused, their constants folded first (2026-10-08)
80d542e qbe, eval: conditions and logical constants at the w65816 widths — three silent miscompilations (difftest, 2026-10-08)
11db807 qbe: file-scope statics are emitted name.<TU> so two sources may share a static (2026-10-05)
a1474c4 qbe, expr: qualifiers and widths the w65816 target dropped — four silent miscompilations (2026-10-03 campaign)
354a845 OpenSNES: __ramcode, a function specifier for the RAM code window
771bdf0 expr: typechar.u.basic, not u.arith, in the fork's type layout (adapts 23c57a7)
c7e96cc util: Check for overflow in array grow (upstream a964406, merged with 0efca54's empty-array rule)
b9ff678 test: Add some tests for VM declarations and character constant escapes (upstream 057381e)
19b6342 expr: Prevent overflow during escape parsing in char/string literals (upstream 3ea7d07)
f285832 Fix ordinary character constants with hex/octal escapes larger than 0x7F (upstream 23c57a7)
d1f8745 qbe: bit-field extraction pads to the IR class width; long compares use the l class (c_features ROM, review C2)
0766f7d pp: no NULL + 0 when a macro call collected no argument tokens (UBSan on clang 18, upstream suite H1)
7edea70 util: arrayforeach forms no end pointer over an empty array (UBSan on clang 18, sanitizer job H3)
0efca54 qbe: never form NULL + 0 over an empty growable array (UBSan on clang 18, sanitizer job H3)
98ecf20 qbe: drop three dead fork-local symbols so cproc-qbe builds clean under -Wall -Wextra (gaps review H2)
6d3953d qbe: a pointer object's access is not tainted by its pointee's qualifiers (chantier A9)
d35c136 expr: a const pointer target satisfies __far (chantier B2, Phase 3)
f32e712  Add the __far type qualifier (chantier B2, Phase 1): QUALFAR, `farram` access flag, section ".far"; objqual() fixes pointer-to-const globals sectioned into ROM
1a626e2  qbe: namespace anonymous local-linkage globals per translation unit
e045ccc fix(qbe): int->class mapping and operand widening for a 4-byte `l`
6bdd923  feat(65816): pointer size/align 8/8 → 4/2 (chantier A6.1)
cceac4b  fix(65816): preserve volatile through QBE IR  (chantier A2)
7f26c16  fix(65816): align int/long type sizes with the w65816 target  (chantier A1)
3618c72  fix: eliminate all Clang warnings
ea95cac  fix: initialize all struct type fields in mktype() to prevent UB
801c3e6  fix: add cleanup functions to free maps, arrays, and paramtemps at exit
d15362a  fix(65816): string constification + unsigned promotion detection
03842ce  fix(qbe): pass const-qualified data sections to QBE backend
d929b94  fix(w65816): fix pointer and type handling for QBE IL generation
```

`mktype()` UB (ea95cac) was discovered after a build silently produced a struct
in ROM instead of WRAM — that's the kind of regression a careless submodule
bump would re-introduce.

The chantier-A1 patch (7f26c16) reduces `sizeof(int)` from 4 to 2 and
`sizeof(long)` from 8 to 4. The pointer size deliberately stays at 8 (its
own structural defect is tracked as A6 in the structural-defects catalogue;
reducing pointer storage cascades through QBE w65816's indirect-call emit
pass). Empirically validated against the full quick test suite.

### compiler/qbe — 187 patches since the fork's squash root 77fe846 (the bulk of the SDK's compiler magic)

Upstream base: QBE `120f316` (2025-05-30, "skip deleted phis in use width
scan"), located by blob matching on 2026-09-13 — the fork's root commit is
a squash, so `git merge-base` cannot tell. The three upstream suites run
on the fork binaries via `make test-toolchain-suites` (known-fail
ratchets in `devtools/toolchain-suites/`); QBE's `tools/test.sh` is
56/56 on the host target since `fe42eac`, and must stay so on every bump.

Selected highlights (full list via `git -C compiler/qbe log HEAD --not upstream/master --oneline`):

8270531 perf(w65816): a long shifted left by 8 to 15 is a byte move — `emit_kl_shl_byte` (shl, the rest per bit); 16 calls of `<< 8` 22696 -> 6576 master cycles; `QBE_NO_KL_BYTE_SHIFT=1` (2026-12-12)
47b6853 perf(w65816): a long shifted right by 8 to 15 is a byte move — `emit_kl_shift_byte` (shr and sar, the rest per bit); bench `fixed` 93277 -> 76704 master cycles; `QBE_NO_KL_BYTE_SHIFT=1` (2026-12-12)
```
5526eee perf(w65816): a call's release waits for the next release — `relax_branches` (`peephole_pop_defer`, before `peephole_pop_merge`) drops the release after a `jsl` when the straight line reaches another release, adds its bytes there and reads the `N,s` between with them; 1121 deferrals, .text of the example ROMs 264075 -> 257984 bytes; `QBE_NO_POP_DEFER=1` (2026-12-12)
c265f38 perf(w65816): two stack releases in a row are one — `relax_branches` (`peephole_pop_merge`, before `jt_rewrite`) merges a call's release (`tsa/clc/adc.w #N/tas`, `tax`…`txa`, `plx`) and the release right after it (the epilogue's, mostly) into one add; .text of the example ROMs 264699 -> 264075 bytes; `QBE_NO_POP_MERGE=1` (2026-12-12)
0b47f44 perf(w65816): a conditional jump to a bare return is the return — `relax_branches` (`tail_rtl_cond`, after the sweeps' fixed point) rewrites a triple `bxx + / jmp @L / +` left long, `@L` a bare `rtl`, as `bxx + / rtl / +`; the 4 triples left on the examples and the library, -8 bytes of C code; `QBE_NO_TAIL_RTL=1` (2026-12-12)
ddaa17f perf(w65816): a jump to a bare return is the return — `relax_branches` (`tail_rtl`, before the sweeps) replaces an unconditional `jmp`/`bra` to a block that is `rtl` alone or `txa`/`tya` + `rtl` by a copy of it; 75 jumps on the examples and the library, -347 bytes of C code; `QBE_NO_TAIL_RTL=1` (2026-12-11)
d26e3be fix(w65816): a repeated compare of memory is kept — `cmp_repeat` takes an immediate or a stack slot only: a `volatile` global read twice by the C lost its second read (2026-12-11)
97cbf4f perf(w65816): a compare repeated across one branch is dropped — `relax_branches` (`cmp_repeat`, in its fixed-point sweeps) drops a `cmp`/`cpx`/`cpy` identical to one before it across at most one conditional branch and labels nothing else names; 34 compares on the examples and the library, -39 bytes of C code; `QBE_NO_CMP_REPEAT=1` (2026-12-11)
e8525cc perf(w65816): a jump to the next instruction is dropped — `relax_branches` deletes a `jmp`, `bra` or conditional branch whose target is reached through lines that emit no byte, in its fixed-point sweeps; 55 of 1801 local jumps on the examples and the library, -132 bytes of C code (2026-12-11)
0f09996 perf(w65816): short branches to the fixed point, with exact reach — `relax_branches` repeats the decision over the function's lines until no triple `bxx + / jmp @L / +` shortens, then prints; limits 127 forward / 128 back (exact: the bound is the displacement), was 124 both ways in one pass; `QBE_SHORT_ONE_PASS=1` the old pass, `QBE_SHORT_FAULT=1` the provoked fault (forward 128: the link refuses), checks `short_branch_fixpoint`, `short_branch_fixpoint_off`
454023d perf(w65816): two bytes packed into a word in five instructions — `mark_pack` rewrites `or (extub a | and a, 255), (shl b, 8)` (either order, all `w`, both pieces read by the `or` alone) into the emitter's own `pack b, a`: `lda b / xba / sep #$20 / lda a / rep #$20`; `QBE_NO_PACK=1` byte-identical, `QBE_PACK_FAULT=1` the provoked fault (fixture `pack`)
ba21f67 perf(w65816): a loop whose test reads a global bound tests at its bottom — `rotatable` also takes up to two loads before the compare (16 bits straight off a symbol, `volat` 0, read by the compare alone, not coloured X or Y: `rot_load_ok`), emitted again by the copy; `QBE_NO_ROTATE_LOAD=1` keeps the one-compare rule
09ad856 fix(w65816): an immediate is as wide as the accumulator — a byte store leaves A at 8 bits for the next one, and the next store's `emitload` of an address printed `lda.w #sym` under that `sep #$20`: the CPU ran the high byte as an opcode (since 8f49c2f, 2026-02-08); `emitload_adj` prints `lda.b #<(sym+k)` / `lda #k` with an 8-bit A; `width_guard` reads every function's final text and stops on an immediate encoded at another width than the CPU runs it, or a block label reached at 8 bits; `QBE_WIDTH_FAULT=1` the provoked fault (check `byte_imm`, fixture `byte_imm`, `devtools/check_accu_width.py`, 2026-12-08)
53cc055 fix(w65816): no symbol the C uses may start with `_`, which WLA-DX keeps inside its section — `wla_name_guard` refuses, with the source file and the identifier, every name a unit uses (a function's symbols, an object's addresses) that starts with `_`, worded as the definition when the unit defines it, and the label of an unnamed object when the source file's name starts with `_`; judged once the unit is parsed, before any inliner; a definition nothing names is left alone (the library's `__opensnes_force_emit_*`); a static `_t` of main.c read the function main (wlalink retries `_t.main` as `main`); `QBE_LABEL_FAULT=noguard` (refusals `negative/underscore_*`, `negative/_stem`, check `underscore_names`, 2026-11-30)
a42bcf8 perf(w65816): a value tested by a mask stays in A, and what A and the flags hold is known in more places — (i) `and x, K` used only by its jnz is `bit.w #K`, A keeps x; (ii) xflow keeps A across `sep` / `rep` of the widths; (iii) pp_nz_dead_after walks through `jmp`, `+` labels, `bit #imm` and a branch that reads no N; (iv) xflow reads a function with an instruction on a `+` line; `QBE_NO_AND_BIT` / `QBE_NO_XFLOW_WIDTH` / `QBE_NO_NZ_FOLLOW` / `QBE_NO_XFLOW_PLUS` byte-identical, `QBE_LOTA_COUNT=1` the candidates, `QBE_LOTA_FAULT=i|ii|iii|iv` the provoked faults (check `lota_and_bit`, lot A, 2026-11-30)
9c97bbc fix(gvn): assoccon leaves a pair whose inner operation is narrower alone — a `w` operand of an `l` instruction is legal IR on w65816 (usecheck, read zero-extended) and phicopyref makes one when it puts the `w` jnz argument for an `l` 0/1 phi; assoccon asserted upstream's typing (`KWIDE(i2->cls) >= KWIDE(i1->cls)`) and qbe stopped on `((a & 1) ? 1UL : 0UL) & 63`; merging the constants across the widening is wrong for add, sub and mul, so the pair is left alone (difftest_stmt --batch idiom seed 62339485, pinned as `p17`, fixture `assoc_widen`); the corpus byte-identical (2026-11-22)
8591689 perf(w65816): the byte swap of a 16-bit word is one `xba` — `mark_bswap` rewrites `or (shl x, 8), (shr x, 8)` (either order, all `w`) into the emitter's own `bswap` op before every analysis; `sar`, `l` and a count other than 8 refused; `QBE_NO_BSWAP=1` byte-identical, `QBE_BSWAP_FAULT=1` the provoked fault (fixture `bswap`)
71b528d perf(w65816): an equality is compared from the operand A already holds — `eq_swap` for `ceqw`/`cnew` only, when A holds the second operand and not the first, `cmp` the first (Z is the same either way); refused if an operand lives in X/Y or the second is a 16-bit load; `QBE_NO_EQ_SWAP=1` byte-identical, `QBE_EQ_SWAP_FAULT=1` the provoked fault (fixture `eq_swap`)
5a4c275 fix(w65816): the dead-store rule for a commutative operand is for a 16-bit operation only — `mark_dead_stores` case 3 dropped the store of arg[1] of a commutative operation trusting an A-cache swap the 32-bit pair path never makes; a 16-bit compare xored into a 32-bit accumulator lost its slot and the build stopped on `temp_noslot` (difftest_stmt seed 9922, pinned as `p16`, reachable with `static inline` helpers); the corpus and the library byte-identical (2026-11-14)
0f52456 feat(inline): `noinline` is a linkage keyword every inliner refuses — `Lnk.noinline`; the small inliner's eligibility, `auto_inline_ok` (reason `noinline`) and the leaf rule's guess refuse it; `QBE_INLINE_FAULT=noinline` forgets it (check `noinline`); output byte-identical for code that does not write it (I1 S3, 2026-11-14)
7bd8684 feat(inline): `CC_TRACE_INLINE` names why each call stays a call — one `decline` line per call auto_inline_ok or splice_fn refuses (the reason, the test before or after the callee's own inlining, the temporaries counted and those still used, the reason with the site count left out) and one `final` line per function (its IR size after its own copies); stderr only, the output byte-identical (I1 S2, 2026-11-14)
f2e1f03 fix(w65816): no label ends in `.b`, `.w` or `.l`, which WLA-DX reads as an operand size — `inl_label` adds `_` after a copied block's cut label that would (three levels of copies failed the link), `wla_label_guard` refuses any function, block or datum label of that shape (a `static` of a source `b.c` / `w.c` / `l.c` linked to the wrong function); `QBE_INLINE_FAULT=label`, `QBE_LABEL_FAULT=noguard` (I1 S1, 2026-11-14)
3f469bf perf(w65816): a far pointer read in its direct-page slot, stepped on 16 bits when one object of the unit is all it can point into — `peephole_dp_ptr` (the staging into tcc__r9 goes, `[tcc__lf+N]`, last of the text rules) and `farptr_web` / `farptr_step` (an object never crosses a bank; a pointer from one object of the unit, only dereferenced, adds on its low word); `QBE_NO_FARPTR_DP=1` byte-identical, `QBE_FARPTR_TRACE`, `QBE_FARPTR_FAULT=1..4`, `QBE_FARPTR_ASSERT=1` (lot E1, 2026-11-14)
1888e97 fix(w65816): the X/Y colour reads a decomposed address's base and index only for the kinds that set them — a near dereference's entries were a former function's (an assertion on two programs of the 20 000-seed statement hunt) (lot XY, 2026-11-14)
ca35268 perf(w65816): the X/Y colour as a lot, the loop rule kept where no coloured value lives — byte ranges of the coloured values passed to `peephole_loop_x`, the loop rule's counters learned from a plain emission stopped after it, webs joined only when no two members live together; `QBE_XY_ASSERT=1` (shadow slots, `stp` on a difference), `QBE_XY_FAULT=3`; compile time +2.5 % (lot XY, 2026-11-14)
b7883df perf(w65816): G1 probe, a value that lives in X or Y, proved by its own emission — a third colour in `color_slots` (a web of 16-bit temps with an index use or a loop phi, never across a call, in X or Y), the function emitted again until its own text proves every coloured value; `QBE_NO_XY_COLOUR=1`, `QBE_XY_TRACE=1`, `QBE_XY_FAULT=1|2` (G1 probe, 2026-11-13)
1aeda99 feat(w65816): the static-frame side table is written for every function, frames on or off — the S0 comment lines always, `sf=` (0 until a frame is given) and `; sframe table 1`; read by opensnes-rom place / check --objects; `QBE_SFRAME_FAULT=noedge` drops a call from the table (the check must refuse); the ROMs do not change (L4 S1, 2026-11-14)
42c86ad feat(w65816): QBE_SFRAME_DUMP writes what a static frame would take, as comments — after each function's `.ENDS` (no text pass sees them): candidate or why not, stack and parameter bytes, every IR call with its argument bytes, the unit's address-taken names; read by devtools/sframe/sframe_count.py; the ROMs do not change (L4 S0, 2026-11-13)
650a80e perf(w65816): tcc__lf has 20 words, and a plain source is the operand in place — peephole_fuse_indexed folds `lda SRC / sta T / ldx|ldy / lda Y / op T` into `lda Y / op SRC` (switches QBE_LF_WORDS, QBE_NO_PEEP_FUSE_SRC)
a0c9619 perf(w65816): a dense switch is a jump table — the compare tree stays in the IR; jt_find evaluates a region of compares on one 16-bit value on all 65536 values and emits `asl a / tax / jmp (@jtt.N,x)` and a `.dw` table before `.ENDS` from 4 cases and 4 compares, 3 slots a compare (a range test is not a dispatch); the text passes see a group of `bvs` to the targets in place of the jump, rewritten by jt_rewrite; gapbench state 1.41 -> 1.35; `QBE_NO_JUMP_TABLE=1`, `QBE_JT_TRACE=1` (L2, 2026-11-12)
70fa55c perf(w65816): two masks in a row are one — `and.w #K1 / and.w #K2` is `and.w #(K1 & K2)`: a byte read and its zero extension each masked the value; gapbench 2.22 -> 2.20; `QBE_NO_PEEP_AND2=1` (A6a R5, 2026-11-11)
a475b76 perf(reassoc): a constant added to a loop counter goes into the symbol — `sym[i + k]` folded into `sym+k*s` only when i's own definition bounded it; testbound now takes the bound from a dominating `cultw i, N` (a loop's counter in its body), and the old add goes when the extension was its only use (ivar then scales the counter); the fill unrolled by hand 44157 -> 17718 cycles; `QBE_NO_REASSOC_LOOP=1` (A6a R4, 2026-11-11)
ab06b6b perf(w65816): a load of what A already holds goes, across blocks — peephole_xflow carried A's slot across blocks for the tax rule only; it now drops `lda S` when A equals S on every way in and N/Z are dead (pp_nz_dead_after), and the base pass's `sta S / ldx P / lda S` takes ldy / tyx / txy and a block label; the fill's loop body is one store; gapbench 2.31 -> 2.22; `QBE_NO_PEEP_AFLOW=1` (A6a R3, 2026-11-11)
780f5e9 perf(w65816): the counter of a rotated loop in Y when X is taken — the loop rule refused a body that wrote X (a table lookup, a second index) and left the counter in memory; a second pass uses Y when nothing but the counter's own reads writes it, and both passes now read `lda S / tax|tay`, `ldx|ldy S` and `lda P / clc / adc S` (commuted); gapbench 2.44 -> 2.31; `QBE_NO_PEEP_LOOPY=1` (A6a R2, 2026-11-11)
b6e3071 perf(w65816): a byte read is a word read and a mask — `lda / and.w #$00FF` with a 16-bit accumulator in place of `sep #$20 / lda / rep #$20 / and`; never for a volatile access nor an address whose constant part is outside low RAM and banks $7E-$7F (a register may have a read side effect); gapbench geometric mean 2.55 -> 2.44; `QBE_NO_BYTE_WORD=1` (A6a R1, 2026-11-11)
79ee5d9 gvn: a divide or remainder of two constants is folded — an integer div / rem is pinned (it may trap) and dedupins skipped every pinned instruction before foldref, so `19391 / 3584` called __sdiv16; it now goes through foldref, which refuses a zero divisor and INT_MIN / -1 at the class width; shard_dash and world_sprites lose 1 and 6 helper calls, the library byte-identical (2026-11-07)
1dee06b perf(w65816): a leaf above 16 words keeps its costliest temps in tcc__lf — one word too many sent every temp of a leaf to the stack; it is coloured again as a function that calls with no temp crossing a call (costliest first in tcc__lf, the overflow on the stack); a 16.16 path walk 53 -> 42 instructions a turn, frame 40 -> 10 bytes, the corpus byte-identical; `QBE_NO_LEAF_SPLIT=1` (2026-11-04)
42abcce perf(w65816): the per-object loop, 64 to 55 instructions: one-word copies share their source's slot, sinkload, peephole_slotdead
b8d9155 inline: a spliced block's label keeps the callee's name — inl51_userInput.3.if_false.536, where it read inl51.if_false.536; the splice's number and the block's index lead the label, so a chain of names cut at 80 characters never merges two blocks; the code is byte-identical on the 60 ROMs of the corpus (a request from a porting tool that names the routine behind a divergent write, 2026-10-30)
ad9fe6c w65816: a far u32 load whose one use is the next add is emitted inside it (the value goes from the table to the adc), and a multiply by a power of two lets its operand's dead high half stay dead — tab[i] with a u16 i no longer writes the widened index's high word; 62 -> 48 instructions; `QBE_NO_LOAD_ADD_FUSE=1`, `QBE_NO_MUL_HIGH_DEAD=1` (a second game, 2026-10-25)
f259a21 w65816: a 32-bit add/sub/and/or/xor/copy result may take its operand's slot exactly (exact-or-disjoint partners, like a phi and its argument; not when the result leads to a load's or store's address, which the access may fold), and a constant $FFFF half of a Kl and is not emitted — a 16.16 loop's phi moves gone, 83 -> 62 instructions; `QBE_NO_KL_SHARE=1` (a second game, 2026-10-25)
40839d8 w65816: an alloc of a run-time size is refused — it had a fixed 2-byte frame slot; a defence behind cproc's VLA refusal, for any other front end (audit 04-1, 2026-10-17)
d1ad402 reassoc: the symbol of a union member, `add $u, 0`, folds like a bare one (a game built on the SDK, 2026-10-16)
653b143 w65816: a far pointer walked by a loop kept in tcc__r9 for the whole loop — staged once before the header, its step written to tcc__r9, copied back on the way out when read after; `QBE_NO_PEEP_R9LOOP=1` (a game built on the SDK, 2026-10-16)
f3bb5bf reassoc: the constant of a bounded index folded into the symbol it indexes — `buf[i + 8]` reads `buf+16,x` on `buf[i]`'s X when i is proved bounded (extub, and with a constant, shr), never from an out-of-bounds access being undefined (owner decision); `QBE_NO_REASSOC=1` (a game built on the SDK, 2026-10-16)
b6d9571 w65816: a value stored only to be copied goes to its slot at once; a counted loop tests at its end — peephole_forward_store (`q += stride` straight into q), the reload rule past a label, peephole_dec_loop (`dec n / bne @body`); `QBE_NO_PEEP_FWDSTORE=1`, `QBE_NO_PEEP_DECLOOP=1` (a game built on the SDK, 2026-10-16)
f9c83c0 w65816: the staged pointer survives the ops that do not write tcc__r9; a stored value ORs the next load directly — q[0], q[1], q[2] in a loop staged q before each read, across the `asl a / tax` of an index; `sta T / ldy / lda Y / ora T` → `ldy / ora Y` (a game built on the SDK, 2026-10-16)
42461f9 w65816: the peephole's liveness reads `-` labels; a loop counter read after its step stays in A — a variable shift's `-` loop made peephole_flow and pp_slot_live_at give up on the whole function (the OR fusion lost in a large function); that exposed peephole_loop_x keeping `sta 2,s` after the step of a counter whose address is taken, which stored a stale A (difftest_stmt seed 105) (a game built on the SDK, 2026-10-15)
1721f6c w65816: an indexed load stays the operand of what it feeds across an ldx or an ldy, and an and/or/xor keeps tcc__r9 — `d[k] |= p[k]` from ROM into far RAM cost 9 or 10 instructions a word where 5 and 4 do; the fusion puts back the ldx that gave X its value at the first load when X is dead after the operation, and a 16-bit and/or/xor no longer drops the staged pointer (a game built on the SDK, 2026-10-15)
a2cfdff emit: the buffer of an initialized object grows instead of dying at 16384 items — a const table of 16385 elements (16 KB of u8) died with "too many data items", naming nothing; what bounds an object now is the ROM bank, which wlalink says (a game built on the SDK, 2026-10-14)
96be7ae w65816: X known across the blocks of a function, and an indexed load as the operand of what it feeds — two text rules of the peephole stage: a forward analysis of the frame slot A and X equal (a `tax` or `ldx` of what X already holds goes; a function indexing parallel arrays reloaded its index at the top of every block), and `lda SYM,x / sta T / lda Y / op T` as `lda Y / op SYM,x` for cmp, adc, sbc, and, ora, eor; `QBE_NO_PEEP_XFLOW=1`, `QBE_NO_PEEP_FUSE=1` (2026-10-13)
2dd729f w65816: the counter of a rotated loop lives in X — a text rule of the peephole stage: ldx / cpx on the way in, inx or txa/clc/adc/tax as the step, cpx at the bottom, when nothing in the body writes X or the counter's slot and the counter dies with the loop; farClear 31 → 18 CPU cycles a turn; `QBE_NO_PEEP_LOOPX=1` (stage 2 T3, 2026-10-12)
a4ce67c ivar: a loop counter used only as one scaled index becomes that index — a pass before gcm: `for (k = 0; k < N; k++) a[k] = v` runs on j = 2k, stepping by 2, tested against 2N, no shift in the body; exact when nothing wraps at 16 bits, nothing created otherwise; `QBE_NO_IVAR=1`, `-d V` (stage 2 T2, 2026-10-12)
0301a5e parse: a message names the C source when the driver says which (`QBE_SOURCE_NAME`, set by cc65816 before stage 3): `qbe:main.c (IR line N): …` instead of a temporary file nobody can open; `identifier too long` says the 79-character limit and the start of the name (2026-10-12)
c8e0f5f emit: the first operand of a 32-bit divide or remainder keeps its stack slot — the four operations push the second operand first and read the first from the stack, and `(!g ? 1L : 0L) % d` stopped the compiler with an internal error, "has no stack slot" (difftest_stmt seed 364296, 2026-10-11)
fbdda87 emit: a block that ends in a jump to a block made of one compare and its branch (the condition of a `for` or a `while`) emits that compare and branch itself — one `jmp` less every turn; and `lda S` at a block's entry goes when every way in comes straight from a load or a store of S (`peephole_entry`, last and once; kept when anything could read its flags). `for (k = 0; k < n; k++) t[k] = 0;`: 36 to 29 CPU cycles a turn (2026-10-11)
9338622 inline: a function that has a section of its own (`__ramcode`, the RAM code window) is never copied into a caller, by either inliner: its body would run from wherever the caller is. `RAM_CODE static void job(void)` with one call site was absorbed into a ROM caller once the leaf rule stopped refusing it (it had hidden the case), and the Super FX library test ROM never finished; a non-leaf one could already be absorbed before. A caller in such a section may absorb an ordinary function (2026-10-10)
fe9b7e3 emit: `peephole_flow`, liveness of the sixteen words of `tcc__lf` over a function's text (successors: the next line and the branch target; nothing live at a return; a call does nothing; an 8-bit store is neither a read nor a kill; anything unrecognised leaves the function alone). A `sta.b tcc__lf+N` nothing reads afterwards goes even when the slot is read elsewhere in the function, which in a large function is every slot. QBE_NO_PEEP_FLOW=1 turns it off (issue #166; 2026-10-10)
03bc837 emit: `color_slots` places temps in decreasing order of QBE's cost (use count weighted by loop depth, `fillcost`) instead of definition order, so the sixteen direct-page words of a function go to what its loops use and not to its setup; needed once a looping leaf may be poured into a big caller (the commit below), whose own temporaries came first. QBE_SLOT_ORDER=def restores the old order (issue #166; 2026-10-10)
8df59cb inline: the rule "a leaf above 16 IR instructions is not absorbed into a caller that keeps a call" (25145b1, the same morning) is off unless CC_INLINE_LEAF_MAX is set: after the direct-page temps, the index computed once and the in-place loop variable, a leaf loses little by being poured into such a caller, and the rule evicted a hot static the day its caller gained one cold call. With it off: `depot` -5.7 % (issue #166; 2026-10-10)
5784dbc emit: `peephole_late`, run once after the peephole has settled: `lda.b S / tax / lda` is `ldx.b S / lda`; `lda.w #0 / sta M` with A reloaded after is `stz M`; `lda.b S / inc a / sta.b S` is `inc.b S` (dec likewise); a constant stored to several places is loaded once. 16-bit accumulator only, direct-page slots only for ldx/inc. Inside the loop the new forms hid dead stores from the older rules (tried: slower). QBE_NO_PEEP_LATE=1 turns it off (issue #166; 2026-10-10)
2872cf7 isel: the constant count of a shift is cut to a word (16 bits here): the front end passes `x >> (s16)(3 + 0x20000000UL)` as `shr x, 536870915` and the emitter read "16 or more", result 0; a count in a temp was already read as its low word (difftest seeds 102026, 102200, 103718, three expressions in 144,000; 2026-10-10)
61c373f emit: the slot colouring lets a phi share the slot of the value that feeds it (its own argument on an edge no longer counts as interfering; the phi move is then nothing) and a 16-bit add/sub/and/or/xor/copy share its operand's; an argument asks for its phi's slot, a phi for an argument's; two 32-bit ones share exactly or not at all. `i++` is `lda S / inc a / sta S` and the back edge copies nothing. QBE_NO_PHI_SHARE=1 / QBE_NO_OPND_SHARE=1 turn each off (issue #166; 2026-10-10)
79ff312 copy: `defwidthle` took a phi it was already proving "no wider than 8 bits" as proven for ANY width asked; through an `extsb` the question becomes "no wider than 7", so `v = sar (extsb v), n` in a loop made `(u8)v` after it lose its `extub`, and a negative v reached a 16-bit xor with its high byte set. Inherited from upstream QBE. The phi's mark now carries the width being proven (difftest_stmt seed 241214, one program in 40,000; 2026-10-10)
635044f gcm: sink() moves the address of a load or store next to it and no longer copies that address's operands with it: every access of `a[i]` carried its own `mul i, 2` (`lda i / asl a / tax`), a dozen per iteration in a loop over parallel arrays; QBE_SINK_DEEP=1 restores the copies (issue #166; 2026-10-10)
757df81 emit: in a function that CALLS, a temp that is not live across any call gets a direct-page slot (`tcc__lf`, slot numbers from DPSLOT; first fit in 16 words, the stack when full or when a call is crossed); QBE_NO_DP_TEMPS=1 turns it off (issue #166; 2026-10-10)
25145b1 inline: a static function with ONE call site (address not taken) is inlined whole, control flow included, and not emitted; `static inline` with several sites is copied at each, up to 160 IR instructions (CC_INLINE_MAX_BIG); a leaf above 16 IR instructions is left alone when its caller still calls something else (it keeps its direct-page frame; CC_INLINE_LEAF_MAX); QBE_NO_AUTO_INLINE=1 turns it off (issue #166, pattern 9; 2026-10-10)
d831408 emit: the peephole drops `cmp.w #0` after the flags are set and a direct-page slot nobody reads in the function (issue #166; 2026-10-10)
0288ec6 emit: a peephole over the emitted text — `sta S / lda S`, a store overwritten unread, a load overwritten, `lda S / tax` with X already holding S (issue #166, patterns 1, 2, 4; 2026-10-10)
316955e emit: a conditional over a near target is one inverted branch — `bcs @target` for `bcc + / jmp @target / +`, on an upper bound of the distance (issue #166, pattern 5; 2026-10-09)
8d514fb emit: a plain object indexed takes abs,x, not long,x — `lda.w sym,x`, a byte and a cycle less (issue #166, pattern 3; 2026-10-09)
58449ce emit: every octal escape of a string is a byte, not only \000 — `"\n"` came out as 0 '1' '2' (2026-10-09)
c794f42 w65816: the frame of a leaf function is in the direct page, `tcc__lf` (2026-10-09)
576aa1d w65816: a static function whose address is never used does not open with rep #$20 (2026-10-09)
44bfca5 copy: two phis are the same only if they have the same class — a long lost its high half to its truncated copy (difftest_stmt seed 124152, 2026-10-09)
efc6996 w65816: a 32-bit temp of which only the low half is read takes one word of frame (2026-10-09)
db935a1 w65816: the value a block returns, produced by its last instruction, gets no slot in any function (2026-10-08)
c88fc56 w65816: a parameter is read in place in every function, a temp that never touches its slot gets none, and a 32-bit multiply by 2..256 loads its operand once (2026-10-08)
e24db85 w65816: a promoted local no longer keeps its words of frame (2026-10-08)
2f09916 copy: shift widths are computed at the target's word size — `(v >> 15) & 1` lost its mask, a silent miscompilation since the fork's first commit (difftest_stmt seed 54084, 2026-10-08)
c566d99 w65816: every near access through a temp is X-indexed (`p->field` as `lda.l N,x`), and X is remembered between accesses (2026-10-08)
f6e5aea w65816: near sym[index] uses indexed-long addressing; a 16-bit value times a small constant gives its 32-bit product inline (2026-10-08)
cc3b9e0 w65816: a far access keeps its short form only for an index known >= 0 — `(far_arr + 8)[-1]` read and wrote the next bank (2026-10-08)
b2a7a26 w65816: a 32-bit compare does not take its first operand from A — an internal error on `cnel` of a 16-bit temp (difftest_stmt seed 19645, 2026-10-08)
f25d973 cfg, copy, w65816: a condition branches where it is decided — jump threading, compare scheduled last, sign and 32-bit equality tests fused; gvn's phi inference on a dead edge fixed (2026-10-08)
f832c8e gcm: the sunk copy takes the sunk operands, and what sink leaves unused is removed (2026-10-08; upstream candidate)
bbdc317 w65816: floating point is refused; a Kw temp returned as 32 bits keeps its low half (2026-10-08)
7b06495 w65816: the two ways out of a branch do not share A; leading zero-fills are data; 2048 temps, checked (difftest_stmt, 2026-10-08)
68e6e8a w65816: phi moves as a parallel copy; the high half of a Kw operand is 0; dead high halves stay dead (difftest_stmt, 2026-10-08)
b0b78af fold, gvn, w65816: constants and branches at the target's widths; a frame for a phi of constants (difftest, 2026-10-08)
a89fd88 w65816: a function in section ".ram_code" joins the RAM code window
794c6e3 w65816: temps whose lives never overlap share a stack slot (slot colouring from liveness), under a slot-ownership check
77998b5 fix exponential complexity in usewidthle() (upstream b58e2e6, cherry-picked 2026-09-26)
ceead63 w65816: every Kl read of a high word checks that a producer wrote it (Kl high-half invariant); Ocopy Kl moves both words
c3c205d w65816: the address of a local carries its bank (lib fixture: collideRect(&a, &b) read a wild bank)
1422c17 w65816: print unsigned temp ids with %u in the emitter's debug comments (cppcheck, review H4)
9e2307c w65816: five fixes from the c_features runtime ROM (variable Kl shifts, signed compares with overflow, Kl compare fusion, jnz on Kl, sign extension vs ldy) and a refusal that names the feature
d5484d4 amd64: no NULL + 0 over the argument class array of a call without arguments (UBSan on clang 18, upstream suite H1 on x86_64)
fe42eac parse: keep the type table alive until the collected functions are emitted (upstream suite H1: use-after-free at pass 2 on every target but w65816)
22568cb emit: keep upstream's ELF emitters next to the WLA-DX ones, dispatched on the target (H1: lets tools/test.sh run)
7df4820 parse: do not memset a NULL temporary hash table (UBSan, sanitizer job H3)
ca50db8 Place C const data in the memory map's asset banks by default (chantier #127.3)
852cea4 Only the volatile bit pins loads in loadopt / promote / gcm (chantier A9)
7118e4c w65816: bank-honouring codegen for far RAM (chantier B2, Phase 2)
80eaea2 Accept the `farram` access flag and section ".far" data (chantier B2, Phase 1)
8fbdc29 fix(w65816): emit the bank half for Kl phi args (conditional far pointers)
1f38c0c fix(load): teach load forwarding the target's word size
1884a20  fix(qbe): fold Osar as 32-bit signed on w65816 (chantier A7 Phase 1)
179676e  feat(w65816): chantier A6+A7 — full pointer ABI + Kl pair lowering
5c23467  fix(qbe): guard crash_handler behind __has_include(<execinfo.h>)
444edea  fix(qbe): guard inline_record_dat_ref against DStart/DEnd stack garbage
4de6a97  chore(qbe): install SIGBUS/SIGSEGV crash handler with backtrace
eaf6116  refactor(qbe): replace open_memstream with 2-pass parse architecture
2d3af4d  feat(w65816): chantier A6.8 — large-frame indirect addressing + Kl slot widening
9878b9f  fix(build): apply chantier A2 hygiene fixes to clean compile
90b81e1  fix(w65816): respect volatile loads/stores via `volat` IR keyword  (chantier A2)
d9483ee  fix(w65816): restrict leaf optimization to actual leaf functions
b064fbd  fix: eliminate all Clang warnings in QBE w65816 backend
ed0c7ee  fix(w65816): alloc computes absolute stack address via TSA
64eabff  feat(w65816): emit __sdiv16/__smod16 for signed division and modulo
fd1bebb  fix(w65816): emit .ACCU 16 and .INDEX 16 for WLA-DX register size tracking
b45ebdc  feat(w65816): composite constant multiply and inline-mul dead store elimination
ded72c5  fix(w65816): fix variable shift stack offset after pha
bab0164  feat(w65816): lazy rep #$20 for pure tail call functions
ed840fb  feat(w65816): tail call optimization for frameless functions
b56fa3d  feat(w65816): direct page .b for tcc__ registers and div/mod return in A
ea06b2f  feat(w65816): INC/DEC optimization, A-cache survives pha, dead store args
```

These commits implement the cycle reductions documented in
`~/.claude/.../memory/compiler_optimizations.md` (Phases 1 through 7a, total
−22% vs PVSnesLib baseline). Lose them and benchmarks regress.

### compiler/wla-dx — 10 patches since the v10.7 release (link file lines read whole, 2026-12-10; -d keeps what a .DEFINE inside a section names, 2026-11-30; namespace fallback only for a known namespace, 2026-11-30; -d discards SEMISUPERFREE, 2026-11-30; stable section sort, 2026-11-10; chantier #127.3, 2026-09-07; sanitizer job H3, 2026-09-12; HiROM RAM pointers, 2026-09-20; HiROM .sym RAM listing, 2026-09-29; no-room message, 2026-10-14)

```
08c7bcf wlalink: a link file line is read whole up to MAX_NAME_LENGTH + 1024 characters, and a longer line or a longer name is refused instead of being cut into two lines
b9a3589 wlalink: -d keeps the section of a label named by a .DEFINE written inside a section, and refuses a live value read from a discarded label
f8ce89f wlalink: a dotted name falls back to its suffix only for a namespace the link knows, and -d resolves it the same way
f6f3ba7 wlalink: -d discards an unreferenced SEMISUPERFREE section too, counts _sizeof_label and :label for label, and the discard line gives the section's size
96e7860 wlalink: sort_sections is a stable sort, so the ROM bytes do not depend on the system's qsort
7382e4c wlalink: a section with no room names its first label, and says when it is larger than a bank
8077133 wlalink: the [ramsections] listing of the .sym ignores .BASE too
9002e3d wlalink: the BANK operators ignore .BASE for RAMSECTION labels too
9c784dc Fix two sanitizer findings: a one-byte read before g_tmp on short macro labels, and a signed shift overflow in wlalink's READ_T
86df331 wlalink: .BASE does not apply to RAMSECTION labels on the 65816
```

`08c7bcf` (2026-12-10): `load_files()` read the link file with `fgets(tmp, 255, …)`: a line of 255 characters or more
was cut in silence, its rest read as the next line. `make/common.mk` writes the library's objects by absolute path, so a
project in a deep directory got `LOAD_FILE_DATA: Could not read all … bytes of "…/dir/"` (a path of 251 characters plus
the object's name), and the rest of a cut line could have named an object of the current directory or changed a
`[definitions]` value. The three reads (the main loop, `[sectionwriteorder]`, `[ramsectionwriteorder]`) now take a
line of up to `MAX_NAME_LENGTH + 1024` characters (3 071; a CR counts) and refuse a longer one
(`file:line: LOAD_FILES: line longer than 3071 characters.`, exit 1); a token longer than `MAX_NAME_LENGTH` on a line
that fits is refused too (`a name longer than 2047 characters`), since every buffer it is copied to (`token`, the
label and section names, `banks`, `slot_name`) holds `MAX_NAME_LENGTH + 1`. `tmp_token` (the link file's or the
libdir's path plus the token) is sized from `g_ext_libdir` and `token`; `files.c` declared `g_ext_libdir` one byte
shorter than `main.c` defines it. The 67 example ROMs are byte-identical. Fixture
`testing/fixtures/compiler/link_long_line`.

`b9a3589` (2026-11-30): `discard_iteration` counted the labels of a calculation only when the section the calculation
is written in was alive. A definition (`.DEFINE X label+1`, a plain alias `.DEFINE X label`, a chain `.DEF Y label+1` /
`.DEF X Y+1`) is not part of its section's bytes: written inside a section nothing names and used by live code of another
object, `-d` dropped the label's section too and the user got the label's unplaced address (`$0001` for `label+1`), exit
code 0, no message; the same `.DEFINE` at file scope was right. A calculation whose position is
`STACK_POSITION_DEFINITION` now keeps the sections of the labels it names wherever it is written. The same loop read the
alive flag of the NULL `find_section()` returns for a `BANKHEADER` section: a calculation there naming another section's
label crashed `-d` (segfault, measured); bank header sections are looked up first, as the reference loop did. Net under
both: `fix_references` (the `:label` branch and the normal one) and `parse_stack` fail, naming the file, the line, the
name, the label and its section, when a live reference or calculation resolves to a label whose section was discarded.
It cannot fire without `-d` (no section is discarded; an `APPENDTO` source has `alive == NO`, but its labels are moved to
the target before they are given a section) and no known input reaches it with the fix: provoked with the fix reverted
(`PARSE_STACK` on the `.DEFINE` line) and with the reference loop's count switched off (`FIX_REFERENCES`); the `:label`
branch was not reached by any 65816 source tried (`.db :x`, `.dw :x`, `.dl :x`, `pea.w :x`, `lda #:x` are calculations).
A wlalink instrumented for the measurement had found zero live references to a discarded section in the 66 examples:
the 66 ROMs are byte-identical. Fixture `testing/fixtures/compiler/discard_define`.

`f8ce89f` (2026-11-30): upstream's namespace fallback (issue #672, commit `609134b9`) stripped the first dotted part of
ANY name the linker could not find, so `.dw typo.bar, nothing.bar+1` linked both to `bar` without a word (and a C
`static` named `_t` read the function `main` through `_t.main`, which qbe now refuses on its side). The prefix is now
stripped only when it is a namespace the link knows: a section of that namespace (`.SECTION … NAMESPACE`, `.INCLUDE …
NAMESPACE`), or at least one label named `prefix.something`. Otherwise the link fails with upstream's own message
(`Reference to an unknown label "typo.bar"` / `Unresolved reference to "typo.bar"`, the text `make/common.mk`'s
`link_hint` reads), followed, when the suffix exists, by one line: `"typo" is not a namespace of this link …, so
"typo.bar" is not read as "bar"`. One function, `find_label_or_namespace_fallback()` (`analyze.c`), serves the plain
references and the calculations of `write.c` and both loops of `discard.c`, which looked labels up without the
fallback: under `-d` a label reached only through `namespace.label` lost its section and the reference was written as
`$0000`, silently (measured with the `f6f3ba7` linker on a 65816 source and on `testing/fixtures/compiler/link_namespace`).
A wlalink instrumented to log the fallback relinked the 66 example ROMs and four games built on the SDK: 0 hits; the
corpus has no `NAMESPACE` directive, and the 66 ROMs are byte-identical.
**Divergence from upstream, given up on purpose**: an `ISOLATED` namespaced include whose namespace has neither a
section nor a label of its own no longer falls back. Upstream's `tests/gb-z80/namespace_test_6` relies on it (`yum.foo
-> foo`, `yum.nam -> nam`) and now fails to link with the line above; nothing in the objects tells such a namespace
from a typo, and no command-line switch brings the old rule back. Write one label in the include (it then is
`ns.label`, and `ns` is known) or name the global label as it is. `namespace_test_1` to `_5`, `8080/linker_test`,
`8080/makefile_generation` and `65816/linker_test` pass unchanged (`wla-gb` and `wla-8080` built out of tree for the
check; the SDK builds neither, so the toolchain-suite ratchet does not run the gb-z80 tests). Fixture
`testing/fixtures/compiler/link_namespace`.

`96e7860` (2026-11-10): `_sections_sort` returned -1 for two sections of the same priority and size in both
directions, which is not an order, and `qsort()` placed them as its implementation pleased (glibc keeps the original
order; macOS and MinGW do not). The same sources linked to ROMs that differed by the addresses of RAM variables on each
system (8 variables of the console module in `print_string`; 41 to 51 bytes of 262 144). Ties now keep the position
the section had before the sort. On Linux, which already gave that order, the 65 example ROMs are byte-identical.

`7382e4c` (2026-10-14) changes a message only: a section that finds no
room in ROM is refused naming its first label (for a C const object, its C
name) and, when it is larger than a bank, saying that a section cannot span
banks. A game built on the SDK hit it with a table larger than a bank
that died, one step earlier, in QBE (see the QBE note). No ROM byte changes (88/88).

`8077133` (2026-09-29) is the third place the base leaked: the
`[ramsections]` block of the `.sym`, which listed a HiROM `$7E` section as
`13e:` and bank-0 RAM as `c0:`. No ROM byte changes (84/84 identical); the
far-RAM-band check of `symmap.py` now sees HiROM's sections.

`9002e3d` completes the first one. `86df331` fixed
`get_snes_pc_bank()`; the calculation engine has a second path to a label's
bank — the `:label` operator, `SI_OP_BANK` / `SI_OP_BANK_BYTE` — which added
the item's base unconditionally. Under `.BASE $C0` (every HiROM unit)
`pea.w :var` pushed `$C0` for a variable in a bank-`$00` RAMSECTION, so
**every C pointer to RAM carried a ROM bank on HiROM**, and any routine that
honours the bank byte of its pointer read or wrote `$C0:xxxx` instead of work
RAM. Found by an SRAM round trip on the HiROM fixture
(`testing/fixtures/libtests_hirom`). Not behaviour-neutral: HiROM and FastROM ROMs
change (the bank byte pushed for RAM pointers goes from `$C0` / `$80` to
`$00`); LoROM SlowROM ROMs are byte-identical.

The second patch is what the ASan/UBSan job found on its first run
(`make test-sanitizers`): `decode.c` read `g_tmp[-1]` on any
one-character label inside a macro (`-:` in snesmod.asm), and wlalink's
`READ_T` shifted a byte >= 128 into the sign bit of an int. Both are
upstream bugs; both fixes are behaviour-neutral (byte-identical corpus).

The first local patch on this fork was a deliberate decision (see
`.claude/rules/bank0_budget.md`): HiROM needs `.BASE $C0` on every unit
so data at offset $0000 of a high linker bank is addressed in the full
64 KB view, and upstream adds the base to WRAM labels too ($7E → $13E).

### compiler/wla-dx — previously: pinned to the **v10.7 release**

The submodule HEAD is the `v10.7` release tag (`91c52b1f`), which our
fork mirrors from upstream. Zero local patches.

**Why not the newer master.** upstream master (`4f8bbdce`, `v10.7-9`)
carries a regression: a `SUPERFREE` section that exactly fills a ROM bank
fails to link (`FIX_LABEL_ADDRESSES: cannot map label`). Bisected to
`4c3c042e` (`v10.7-7`, "Added SPAN to .SECTIONs"). The v10.7 **release**
predates it (`v10.7-0`) and is clean — verified by a full corpus build +
suite on 2026-07-25 (74/74 fbhash, 72/72 WRAM, all identical to the
previous `ffe59ca1` pin, so the 90-commit advance is behaviour-neutral).
Reported upstream as
vhelin/wla-dx#729. Do not advance past `a369bec5` (`v10.7-6`) until the regression
is fixed upstream.

## Updating a pin

When a real reason exists to bump a submodule (security fix, feature merge,
upstream resync), do this in **one** commit:

```sh
# 1. Move the submodule to the new SHA
cd compiler/qbe
git fetch
git checkout <new-sha>
cd ../..

# 2. Run the full test suite — this is the gate
make tests
# Must end with `ALL CHECKS PASSED (luna)`. Investigate any failure first.

# 3. Update PINS.md: replace the SHA in the table above, document any new
#    local patches in the per-submodule list. Keep the rationale terse.

# 4. Stage both changes and commit together
cd /path/to/opensnes
git add compiler/qbe compiler/PINS.md
git commit -m "chore(submodule): bump qbe to <short-sha> (<reason>)"

# 5. Push and verify CI green. The verify-toolchain step runs before every
#    build — drift between submodule pointer and PINS.md fails the build.
```

## Drift check

```sh
make verify-toolchain
```

Reads the BEGIN/END block above, compares each entry against
`git submodule status`, and exits non-zero if any submodule's HEAD doesn't
match its pinned SHA. CI calls this before `make release` so a stale or
unauthorised submodule pointer can never produce a release artifact.

## Out of scope (intentionally)

- `docs/doxygen-awesome-css` — cosmetic, third-party, low-risk; not pinned.
- **luna** (test backend) — not a submodule; pinned as a downloaded binary via
  `testing/luna.version` + `scripts/install-luna.sh` (SHA-256 verified).
