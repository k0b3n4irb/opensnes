# Silent defects log — freeze criterion 7

**What this is.** Freeze criterion 7 (owner decision 2026-10-03, plan
approved the same day): *two weeks without discovering a silent defect in
the library, the runtime or the compiler, fixed or not.* A silent defect is
a wrong behaviour that no build step and no test reported — the red and
orange classes of `KNOWN_LIMITATIONS.md`. The criterion as first written
("no new orange entry in `KNOWN_LIMITATIONS.md`") counted only the defects
left open; every defect of the table below was fixed the day it was found,
so it would have been met while we were still finding one every other day.

**How to read it.** One line per defect, by date of discovery. The
criterion is met fourteen days after the last line, **counted from the day
the hunting campaign ends** (below): a quiet fortnight proves nothing if
nobody was looking.

**Effort during the window (2026-10-04, governance audit rec 5).** The
fortnight counts only if someone keeps looking. The minimum, named here so
it can be checked: every week of the window, (a) `make tests` on a clean
tree plus `luna_runner.py --coverage --power-on random=N` with a new seed,
`make test-pal` and `make luna-bench`; (b) one public header read against
its code, chosen by the oldest "last read" date in the table at the end of
this file; (c) the partner reports of the week answered; (d) since
2026-10-08, a long hunt of the two differential tests on seeds never run
before — `make test-difftest SEEDS=A-B` over at least 20 000 seeds, the
range written in the weekly line so the next one starts after it (ranges
used so far: expressions 1-8000, programs 1-12000). Each week's effort
is logged below the table with its date; a week without a line restarts the
count.

**What goes in.** Wrong output, wrong state or lost data in `lib/`,
`templates/`, `compiler/` or `make/`, found by any means. **What does not:**
a wrong sentence in a doc with correct code, a missing feature, a tool
crash that stops the build (loud, not silent), a defect of a partner.

## The log

| Found | Defect | How it was found | Fix |
|---|---|---|---|
| 2026-09-26 | SNESMOD `ResetSound` wrote KOF=$FF then KOF=$00 60 SPC cycles apart, under the S-DSP's 64-cycle poll: stop and pause could leave a voice sounding | reading the driver against anomie-sdsp | `8d83859f` |
| 2026-09-29 | `gsuDmaFullFrame()` wrote a third of the framebuffer on visible lines | `vram_dma_blank.py` (luna `--dma-trace`) | `7a80ac1f` |
| 2026-10-02 | Offset-per-tile off since 2026-09-12: the NMI wrote BG3's VOFS as `y - 1`, but in Modes 2/4/6 BG3 is the offset table | luna's report on `backgrounds/mode6` | `9c34b8cd` |
| 2026-10-03 | `snesmodProcess` latched the H/V counters and read OPVCT once per turn; its wait was not five lines; a full queue was overwritten | CPU trace on luna while reading the 65816 side | `0ff69aad` |
| 2026-10-03 | `snesmodInit` ended on `lda #$81 / sta $4200`: an armed H/V timer IRQ was dropped | same reading | `74b9aeab` |
| 2026-10-03 | `oamDrawMetaFlip` assumed 16-pixel pieces when large, 8 when small, whatever the OBJSEL mode: a flipped metasprite of 32-pixel pieces was drawn 16 pixels off | writing its replacement | `79c5ec73` (the new `oamDrawMetasprite` takes the piece size; the old function ships unchanged until 1.0) |
| 2026-09-26 | the dynamic sprite engine drew its sprites one line lower than `oamSet` (no `y - 1`) | reading after the VOFS change | `2981fe0b` (added 2026-10-03 from the testing audit) |
| 2026-09-27 | a Super FX job started with its IRQ on STOP unmasked and the I flag clear locked the CPU in its IRQ entry | the GSU fixture | `20638bc3` (added 2026-10-03) |
| 2026-09-27 | `gsuSetupHdmaBlanking` wrote HDMAEN bare: every other channel off, and the next `hdmaEnable` switched it off | reading | `73a5644e` (added 2026-10-03) |
| 2026-10-02 | `mode7SetScale(0x0100)` magnified twice: the helpers divided the scale by two | reading the header against the code | `93ff5e2d` (added 2026-10-03) |
| 2026-10-03 | cproc: `++` / `--` on a `FAR` object read bank $7E and wrote bank $00 (the store took the expression's empty qualifier); `reg++` on a volatile stored without `volat` | compiler audit of the campaign, reproduced on luna | `b2967ad2` (fixture `d_quals`) |
| 2026-10-03 | cproc: a whole-struct copy with a 4-aligned member copied two bytes of every four (upstream chunk table: `w` = 4 bytes) | same | `b2967ad2` |
| 2026-10-03 | cproc: `= {0}` on a `u32` array or a struct with an `s32` left the upper halves unwritten | same | `b2967ad2` |
| 2026-10-03 | cproc: a bit-field of a `FAR` object, or of const data read through a pointer, was read in bank $00 | same | `b2967ad2` |
| 2026-10-03 | map module: `mapVblank` wrote `y - 2` to BG1/BG2 VOFS (PVSnesLib's `dispyofs` is already `y - 1`, and 2026-09-12 added a second `dec a`): the map one line too low against the sprites since then | library audit; luna `state`: BG1 `v_scroll` 1022 where BG2-4 read 1023 | `a3190b13` |
| 2026-10-03 | `oamHide` / `oamClear` parked sprites at X = 256, which the PPU counts as X = 0 for its range and time tests (anomie-regs `2304edd2bf6755b9`): a hidden 32- or 64-pixel sprite still spent a slot and tiles on lines 0-47 | library audit + arbiter | `a73e0dbd` |
| 2026-10-03 | `gsuLaunch` / `gsuStartCached` wrote CFGR with MS0 (fast multiply) set while selecting 21 MHz; fullsnes `1adef8e33ff3c4e9`: "MS0 must be zero in 21MHz mode" (`superfx_hello` passes `$A0`) | chips audit + arbiter | `85483738` |
| 2026-10-03 | `consoleInit` read OPHCT/OPVCT without latching them: the H/V part of the RNG seed was 0, the same sequence every boot | library audit; luna: `rand_seed` identical under three power-on states | `81ce2912` |
| 2026-10-03 | `fixLerp` computed `b - a` on 16 bits and took bit 15 as the sign: two values 128.0 or more apart interpolated the wrong way | library audit, arithmetic | `b44b6b45` |
| 2026-10-03 | `gsuSetupHdmaBlanking(0, n)`: a top band of 0 wrote a count of 0 as the table's first entry, which ends the table; the whole frame was then DMAed on visible lines | chips audit, luna `--dma-trace`: 1 844 726 of 2 326 528 VRAM bytes outside blank | `b855ab08` |
| 2026-10-03 | build: `ROM_BANKS` had no upper bound — LoROM 127 put a string literal in WRAM (`$7E:8000`), SA-1 65 put `.rodata` in BW-RAM, the build and `check_bank_reads` stayed green and the text vanished; `GSU_RAM_KB=48` declared 32 KB | build audit, reproduced (luna screenshots) | `c06f4579` |
| 2026-10-03 | build: a changed `GSU_BANK` kept the old GSU program (`.sfx.bin` did not depend on the configuration stamp); `make USE_HIROM=1` after a LoROM build gave a LoROM ROM | build audit, reproduced (`cmp -l`) | `c06f4579` |
| 2026-10-03 | cc65816: the host preprocessor's macros and `<stdint.h>` — `int32_t` 2 bytes, `int64_t` 4, and a ROM that depends on the build machine | build audit, reproduced (`.dw` of `sizeof`) | `70943ae3` |
| 2026-10-03 | `sa1_patch` left every SA-1 ROM's header checksum off by +3 | build audit, reproduced (checker) | `f02958f1` |
| 2026-10-03 | `smconv` wrote a truncated soundbank with exit code 0 on a module with more than 8 channels or too big for SPC RAM | build audit, reproduced (12-channel IT) | `f02958f1` |
| 2026-10-03 | dynamic sprite engine: the VRAM upload queue (128 entries) had no bound; the 129th pending refresh overwrote `.dynamic_sprite_state` | library audit, code | `ee50fbc8` |
| 2026-10-03 | `hdmaIrisWipe` / `hdmaBrightnessGradient` / `hdmaColorGradient` re-called while running restarted the table at the next HBlank: one frame with the top of the table on the bottom of the screen | library audit, luna (`hdma_helpers` f150) | `e92a46c8` |
| 2026-10-03 | `audioSetVoiceVolume` passed 128-255 through to a signed DSP volume: inverted phase | library audit, code | `d853d63f` |
| 2026-10-03 | `apuWaitBoot` waited for ever when the IPL was not running; `audioInit` promised `AUDIO_ERR_TIMEOUT` | library audit, code; libtest `r_apu_boot_again` | `d853d63f` |
| 2026-10-03 | `setMode(mode | flags, 0)` dropped the flag bits of `mode` (BG3 priority) | library audit, code | `65368590` |
| 2026-10-03 | `colorMathInit` wrote COLDATA = 0, which selects no plane: the fixed colour stayed | library audit, code | `65368590` |
| 2026-10-03 | `windowCentered(w, 1)` gave an empty window, odd widths lost a pixel; `windowSplit(0)` left a one-pixel window | library audit, code | `65368590` |
| 2026-10-03 | `apuUpload(…, 0)` uploaded 65 536 bytes; a 17th `snesmodLoadEffect` returned 16, played as effect 0 | library audit, code | `d853d63f`, `b101ead2` |
| 2026-10-03 | SA-1: `.sa1_boot` was `SUPERFREE`; a big program landed in bank 1 and the 16-bit reset vector could not reach it — the SA-1 never booted, no error | chips audit, reproduced (variant of `sa1_hello`) | `208694a7` |
| 2026-10-03 | `audioLoadSample` with size ≡ 1 (mod 256): the end-of-stream handshake raced on an index echo of 0 — timeout and a hung driver | library audit, code; libtest `r_audio_load513` | `8eeda9ce` |
| 2026-10-03 | `hdmaWaveStop` wrote HOFS = 0 over the layer's real scroll | library audit, code | `752742bf` |
| 2026-10-03 | `UNFIX_ROUND(x)` overflowed its 16-bit sum from 127.5 | library audit, arithmetic | `1b4ede5a` |
| 2026-10-03 | `gsuPresentInit` accepted buffers past the first 64 KB of a 128 KB board, which its 16-bit DMA source cannot reach | chips audit, code | `1b4ede5a` |
| 2026-10-04 | `AUDIO_PAN_CENTER` (8) gave L = 7/15, R = 8/15 of the volume: the centre was not centred | library audit row 20, arithmetic | `a93a9301` |
| 2026-10-04 | `sramSave` with a source in ROM bank $00 at or above `$2000` copied WRAM `$7E:xxxx` instead (fast path took every bank-0 pointer for the mirror) | library audit row 22, code; libtest `r_sram_rom0` (negative control: 0x00 before) | `fe43b4f7` |
| 2026-10-04 | `objNew(type >= 64)` indexed past the type tables and returned a live handle | library audit row 24, code; libtest `r_obj_type64` (negative control: handle 0x0102 before) | `9a36bf8c` |
| 2026-10-04 | gfx4snes: more than 1024 BG tiles carried into the palette bits; more than 256 Mode 7 tiles truncated to a byte; a sprite/font tile (no map) mixing two palette banks drew its odd pixels with the wrong colour — all converted without a word | build-tools audit S7/S8/S12, code; three refused fixtures (exit 0 before) | `a0d26613` |
| 2026-10-04 | `mode7_flying` (379 distinct tiles, 123 entries wrapped) and `mode7_racing` (406, 150) for 256-tile Mode 7 maps: wrong tiles on screen since the examples' creation | found by the gfx4snes refusal at the corpus rebuild | `edd54f0f` |
| 2026-10-05 | Object engine: a slot index of 80 or more (`OB_MAX`) given to `objCollidObj`, `objCollidMap`, `objCollidMap1D`, `objCollidMapWithSlopes` or `objUpdateXY` was scaled by 64 and addressed the engine's own state past the pool — slot 106's `xvel` is `objunused`, the free-list head, so `objCollidMap1D(106)` under friction zeroed it and the next `objNew` handed out slot 0 again | reading `object.asm` against the library audit (B l.24); pinned by the libtest vector `r_obj_oob_idx`, red on the previous `object.asm` | `47f40f7f` |
| 2026-10-05 | `objCollidObj`, `mapGetMetaTile`, `mapGetMetaTilesProp`, `profileColorStart`, `dsp1SetCamera`, `dsp1Raster` wrote `tcc__r0` / `tcc__r9` with absolute or long addressing: called from an `nmiSet()` callback (whose direct page is the NMI's own register copy) they clobbered the interrupted main thread's scratch through the `$7E` mirror — a wrong intermediate in whatever C expression the NMI cut | reading the ASM against the library audit's l.21 (which named `profileColorStart` and `dsp1`); addressing-mode scan of every `tcc__r` write in `lib/` | `36b5c03f` |
| 2026-10-05 | gfx4snes `-m`: the map entry's palette bank came from the tile's first pixel, and index 0 is transparent in every bank — a bank-2 tile starting transparent was drawn in bank 0's colours (63 of 64 pixels) | the build-tools audit's open question, measured with a pixel oracle on a four-tile image (`banks.png`); fixture `ROUNDTRIP` in the golden suite | `7a282da7` |
| 2026-10-05 | gfx4snes `-a`: the palette rearrangement ran on the row-major image while the tiles had been converted before — `.pal` reordered, `.pic` on the old indices; `color/transparency`, the one user, decoded 51 056 of 52 509 opaque pixels to the wrong colour since the port (PVSnesLib's tool has the same order) | same oracle, 191 of 256 pixels on the fixture; the example decoded against its own `.bmp` | `7a282da7` |
| 2026-10-07 | `DECLARE_ANIM_CLIP` with 256 frames or more: the count was cast to the `u8` `len` — 256 gave 0 and `animPlay()` stopped the player, 300 gave a 44-frame clip; no error | weekly header read (`anim.h`); refusal fixture `negative/anim_clip_256` (compiled with exit 0 before) | this commit (`_Static_assert` in the macro) |
| 2026-10-08 | QBE folded constants at upstream's widths (32 and 64 bits) while `w` is 16 bits and `l` 32 here: `-(4294967291UL) == 5` was 0, `-22016 * 256U` and `512UL << 31` were nonzero as conditions; divisions, right shifts and compares of folded values the same | `testing/difftest.py` (new that day), seeds 2, 126; pins 1-3 | this commit (qbe `fold.c`: operands and result at `T.wordsz`) |
| 2026-10-08 | A function whose only temp is a phi of constants (`int a = 1; return a && 1;`) got no stack frame while the edge still stored the phi: the store hit the return address or the caller's frame — the function did not return | `testing/difftest.py` (new that day), seed 8 (the ROM never reached the end of `main`); case `frame_for_const_phi` | this commit (qbe `w65816/emit.c`, `can_be_frameless`) |
| 2026-10-08 | A 4-byte value converted to bool was compared in 16 bits: `y && x`, `0 || x` and `(bool)x` were false for a long whose low word is 0 (`0x00010000`), and for a far pointer to offset `$0000` of its bank | `testing/difftest.py` (new that day), seed 8; pins 4-5 | this commit (cproc `qbe.c`, `cnel`) |
| 2026-10-08 | A branch read 32 bits whenever its argument was an `l` temp, and a 16-bit condition could be one: `if ((s16)x)`, `(s16)x ? a : b`, `((s16)x >> 0) ? …` were true for x = `0x00100000`; `(u16)(0x80000000) && y` true as a constant | `testing/difftest.py` (new that day), seeds 57, 116, 829, 5485; pins 6-8; case `long_condition` | this commit (cproc: a 4-byte condition is compared with zero; qbe: `jnz` tests a word, the compare is folded back into the branch; constant branch read at 16 bits) |
| 2026-10-08 | cproc's evaluator returned an operand for `||` and `&&` of constants: `5 && 7` was 7, `0 || 9` was 9, `43732U || x` was 43732 — in enum values, array sizes, initialisers and folded sub-expressions | `testing/difftest.py` (new that day), seed 134; pins 9-10; case `const_logical_value` | this commit (cproc `eval.c`) |
| 2026-10-08 | Phi moves were emitted one after the other: a variable that saves another's value before it changes in a loop read the new value — `for (…) { prev = cur; cur += d; }` left `prev == cur`, a swap in a loop left both equal, a Fibonacci loop returned 512 for 55. In every release | `testing/difftest_stmt.py` (new that day), seed 51, reduced to two statements; pins p0-p6 (eleven of twelve hand-written loops wrong on the old compiler, all right on a host compiler) | this commit (qbe `w65816/emit.c`: ordered parallel copy, cycle through `tcc__r10`) |
| 2026-10-08 | A Kw temp used as the second operand of a 32-bit operation, or feeding a 32-bit phi, had its high half read from the next temp's stack slot instead of 0. Reached when the optimizer replaces a 32-bit `c ? 1 : 0` phi by the condition (`(v3 ? v2 : v3) > y` with v2 = 1) | `testing/difftest_stmt.py` (new that day), seed 2630 (the per-variable probe named the variable) | this commit (qbe `emitop2_high`, `emit_one_phimove`) |
| 2026-10-08 | After a conditional branch, the phi moves of the second way out trusted what the first way's moves had left in A: `do { if (g) break; } while (++j < 3);` wrote the compare's leftover to `j` on the way back up (j ended 255 for 3) | `testing/difftest_stmt.py`, extended that day (calls, switch, break / continue, bit-fields, 2D arrays, pointers to pointers), seed 3, reduced to three statements; pin p8 | this commit (qbe `w65816/emit.c`: `branch_fork` / `branch_join`) |
| 2026-10-08 | A zero-fill placed before the first value of an initialised object was not emitted: `int t[4] = { [2] = 7 };`, a struct whose first bit-fields are 0, any designated initialiser that skips the first member. The object came out short (values moved to the front); for a RAM object the init record announced more bytes than it carried, so crt0 read every following record shifted — wrong globals, or a ROM that never reached `main` | `testing/difftest_stmt.py`, extended that day (calls, switch, break / continue, bit-fields, 2D arrays, pointers to pointers), seed 62, reduced to an empty function (the globals alone failed); pin p9 | this commit (qbe `emit.c`, `DZ` buffered) |
| 2026-10-08 | The backend's per-temp tables held 256 entries and a larger function was not refused: each `idx < MAX` guard stopped tracking on its own side. A parameter kept in memory had its one store skipped (its slot's index was low) while a load numbered past 256 could not be aliased and read the slot, never written — the parameter read back as 0. Three example `main`s are past 256 temps (`sprite_swarm`, `rpg`, `mode7_flying`), none with that pattern | `testing/difftest_stmt.py`, 18 seeds of 7 700 (336, 403, 1790, 2085…), all a variable read as 0; found by reading the post-optimisation IR against the assembly | this commit (qbe `w65816/all.h`: 2048 entries, `w65816_check_temps` refuses more) |
| 2026-10-08 | Floating-point arithmetic compiled: `a * 2.5f` was emitted as a 16-bit integer multiply of the low word, `a + b` as an integer add; only conversions and compares stopped the build | probing what the compiler accepts before extending the generator; refusal fixture `negative/float_arith` | this commit (qbe `w65816/emit.c`: a float class left after folding is an error) |
| 2026-10-08 | `long long` arithmetic compiled at 32 bits: `a + 1` dropped the upper half, `a * b` called the 32-bit multiply, a 64-bit constant expression in a function body was folded at 32 bits | same probing; refusal fixture `negative/long_long`, and `wide_constants_fold` for the constants that must still compile | this commit (cproc `qbe.c`: refused in `qbetype`, constants folded in 64 bits first) |
| 2026-10-08 | A Kw temp returned from a function returning 32 bits (the optimizer returns the condition itself for `x ? 1 : (15 & x)`): `lda #0` for the high half overwrote the low half, which lived in A only | `testing/difftest_stmt.py`, seed 3797, reduced to one statement; pin p10 | this commit (qbe `emitjmp`: `stz`) |
| 2026-10-08 | `(y || K) && 1` returned `y != 0`: QBE's gvn replaces a 0/1 phi under a branch by the branch's condition without checking that both sides jump to the phi's block, and the phi still held the argument of an edge folded away in the same pass. Reached once jump threading (stage S3) produced that shape; never shipped | `testing/difftest_stmt.py`, seed 14657 (in the gate), the day the pass was written | `494a199a` (qbe `copy.c`, `phicopyref`) |
| 2026-10-08 | `gsuDmaFullFrame()` called with the screen off before the letterbox bands exist waited for line 225 exactly, the line the NMI starts on, and returned by a race: the boot of `superfx_3d` lasted 17 or 38 frames depending on the caller's timing | `diff_corpus.py` on stage S3 (offset +20 on one example), then `luna profile` of the boot | `52f2a802` |
| 2026-10-08 | A negative runtime index off a `FAR` address with an offset — `(far_arr + 8)[j]`, j = -1 — read and wrote the next bank ($7F): `sym+off,x` adds the index's low word unsigned. In the compiler since B2 (2026-09) | reading `mark_far_decomp` before extending it (stage S4); confirmed on luna, 0x0000 read for 0x1007 and a write lost | `27afe435` (qbe `idx_nonneg`); cells `r_neg16`, `r_negw`, `r_negp` of the `b2_far_ram` fixture |
| 2026-10-08 | `(v >> 15) & 1` on a signed 16-bit value lost its mask (0 or -1 instead of 0 or 1): QBE's `defwidthle` sized shifts at 32 bits, so a `sar` of a value of 16 bits or fewer looked narrow and the `and` after it redundant. `sa[(v >> 15) & 1]` wrote `sa[-1]`. In the fork since its first commit; no lib or example source affected | `testing/difftest_stmt.py`, seed 54084, on a seed range run for stage S4 | `4d6624b9` (qbe `copy.c`, widths at `T.wordsz`) |
| 2026-10-08 | The high half of a 32-bit multiply by 2..256 of a 16-bit temp came from the temp's stack slot, whose store is skipped when the multiply is its only use: garbage whenever that slot held something else. Twin of the Oshl defect fixed 2026-05-22 (`fix32Sin(64)` = 0), left in Omul | the new `temp_noslot` check of stage S5 turned the read into an internal error on `testing/difftest_stmt.py` seed 74144 | `f700f8f6` (qbe: one load, kept in `tcc__r0`) |
| 2026-10-09 | A conditional with a constant condition returned its chosen operand still a bit-field: the operator around promoted it to `int` instead of using the conditional's type. `b3 - (3 ? bf.b2 : (v2 * v3))`, common type `unsigned`, came out signed: 0xFFFFFF78 for 0x0000FF78 in a `long`. In cproc since the fork | `testing/difftest_stmt.py`, seed 103247, on a range run for stage S5; four expressions measured on luna | `54f2bab3` (cproc `condexpr`); pinned function p12 |
| 2026-10-09 | gvn replaced a 32-bit phi by a 16-bit phi of the same block with the same arguments (`phicopyref` compared arguments, not classes): after `a = 0 - v; j = a;` on a joining path, with `a` a long and `j` a u8, every later use of `a` saw its low word (0 for 0xFFF80000). In the fork since its first commit; 0 of the 86 ROMs change with the fix | `testing/difftest_stmt.py`, seed 124152, on a range run for stage S5; reduced by hand and measured on luna | `477259cd` (qbe `copy.c`); pinned function p13 |
| 2026-10-09 | In a string literal, every byte the front end escapes in octal — control characters, `"`, `\`, anything above 0x7E — reached WLA-DX's `.ASC` as text, except `\000`: `"\n"` was assembled as 0, '1', '2', `"\xF0"` as '\', '3', '6', '0'. Wrong bytes and a longer object than `sizeof` says. In the fork since its first commit; no example has such a literal (0 of 86 ROMs change) | testing `strcmp()` of the new `string` module on bytes above 0x7F: the test read 0x5C for 0xF0 | `36d335e2` (qbe `emit.c`, every `\ooo` as a number); compiler check `string_escapes` |
| 2026-10-09 | Every sprite was drawn one line too high: `oamSet`, `oamSetY`, `oamSetXY`, the `oamSetFast` macros (since 2026-04-27) and the dynamic engine (since 2026-09-26) stored y - 1, on half of the snesdev-wiki sentence (a sprite is drawn a line below its OAM Y) without the other half (scanline 0 is never output, so OAM Y = 0 IS the first visible line). Relative to the backgrounds, wrong since 2026-09-12, when `bgSetScroll` got its own correct - 1: a character stood one line above its floor. 24 example baselines had the wrong picture and five examples subtracted 1 by hand to match | issue #165 (a project lining a sprite up with its background, pixel by pixel against its source art); then the corpus (`9dd075095fd0d965`) and a probe on luna | this commit: the library stores y as given; docs/hardware/OAM.md rewritten |
| 2026-10-09 | The link-time bank guard (`opensnes-rom check`, `check_bank_reads.py`) stopped a symbol's name at its first dot, so every `static` object (`name.unit`) was invisible to it: a bank-blind read of a static const table linked with "OK". No such read is in the corpus today (it passes the fixed guard); the hole had been there since the guard was written | a compiler change under test (issue #166, pattern 3, first version) emitted `lda.w message.main,x` for a const table in bank $07 in 17 examples; the picture comparison caught the pictures, the guard said OK | this commit: both tools read the whole name; a self-test and the corpus |
| 2026-10-10 | `audioLoadSample` returned `AUDIO_ERR_TIMEOUT` for a valid sample whose last index byte is 0 (513, 769… bytes), or not, according to the phase of its polling loop: the driver held its end mark `$FF` only until it read a 0 on the CPU's latch, and for those sizes the 0 was already there (the 2026-10-03 fix removed the hang, not the race) | `libtests` under a compiler step that made that loop a cycle shorter per turn (direct-page temps); read on the driver's side | this batch: the mark is held until the CPU answers with it (`audio_driver.spc700.asm` `load_done`, `audio.c`) |
| 2026-10-10 | `(u8)v` after a loop that does `v >>= n` on a signed char lost its mask: QBE's `defwidthle`, proving a loop phi "no wider than 8 bits", met the same phi again through the `extsb` of the shift, where the question is "no wider than 7", and answered yes on the 8-bit assumption; the `extub` was dropped and a negative `v` reached a 16-bit xor with its high byte set (`g1 = (v1 <= g1) ^ (u8)v1` gave 0xFFFFFFFF for 0xFF). Inherited from upstream QBE; needs a signed narrow variable shifted in a loop, then cast to unsigned and used wider | `difftest_stmt.py` hunt on a new seed range during the Class A validation of another change (seed 241214, one program in 40,000); it failed the same in the tree before that change | qbe `copy.c` (the phi's mark carries the width being proven; a narrower question gets no); compiler check `width_cycle` |
| 2026-10-10 | A shift whose count is a constant narrowed by a cast — `x >> (s16)(3 + 0x20000000UL)`, `x << (s16)(128U * 65536L)` — gave 0: cproc hands the count to QBE un-narrowed (QBE reads a shift count as a `w`), the constant folds to 536870915, and every shift case of the emitter read the whole constant as "16 or more". A count in a temp was read as its low word, so only the constant form was wrong | `difftest.py` hunt on a new range during the Class A validation of the phi-slot sharing (seeds 102026, 102200, 103718: three expressions in 144,000); failing the same on `develop` before it | qbe `w65816/isel.c` (the constant count of a shift is cut to 16 bits before emission); compiler check `shift_count_word` |
| 2026-10-10 | A `RAM_CODE static` function with one call site was inlined into its caller in ROM: its body ran from ROM while the Super FX owned the ROM bus (131,000 bus violations counted by luna, the ROM never finished). A non-leaf one could be absorbed since the whole-function inliner of the same morning; the leaf rule hid the leaf case until it was turned off | the manifests of the Super FX library test ROM, during the Class A validation of step 10 (diff_corpus does not see the fixtures) | qbe `inline.c`: a function with a section of its own is never absorbed, by either inliner; compiler check `ramcode_not_inlined` |
| 2026-10-10 | `examples/games/tetris` enabled its gradient HDMA in mid-frame by a raw write to `$420C`, without the channel's table address and line counter being set: for the rest of that frame the channel wrote direct-page contents to CGADD / CGDATA. The same palette entries at every boot, on colours nobody sees; the reference picture held the corruption | diff_corpus during step 10: a compiler change moved what the direct page held and the playfield border turned green. Same VRAM, same WRAM, different CGRAM (`luna assets-dump`); `--peek-at renderEnableGradient` gave frame 26, line 155 | the example goes through `hdmaSetup()` / `hdmaEnable()` after `WaitForVBlank()`; no other example writes `$420C` by hand |
| 2026-10-10 | Stale objects, three forms of one defect: a project's `.c.o` did not depend on the compiler binaries (after an SDK update `make` said "nothing to be done"); neither did the library's C objects (`make` after a compiler change kept the library's C as the old compiler had made it — our rule "make clean && make after a compiler change" was the workaround); and a `.c.o` did not depend on the `.inc` its source includes | a game built on the SDK, twice the same evening: a compiler step measured to the cycle like the previous one, then a regenerated `res/*.inc` that changed nothing | `d77686d2`: a checksum of the three binaries in `.opensnes_config` and in `lib/build/.compiler_id`; `.inc` beside the sources and in `res/` join `LOCAL_HEADERS`. The first fix (`348e8f52`, the binaries as prerequisites) built NO library C on Windows, without an error: a pattern rule whose prerequisite make cannot find is skipped, and those objects also have a rule without a recipe. One push of develop was red for it |
| 2026-10-10 | `audioLoadSample()` timed out, and every audio call after it, when the NMI fell between the console's last index write and the driver's echo of it: the driver replaced that echo by its end mark about 40 SPC700 cycles later, so a console away for longer never saw it. The driver then waited for a mark no later command sends. Since the audio v2 rewrite; never seen because our fixture loads its samples under a handler shorter than the window | a game built on the SDK, the evening the upload got faster; `luna state --until-pc audio_stream_blocks@timeout` showed the console holding the last index and the driver already showing $FF | `load_done` and the C epilogue: the echo is held until the console shows the mark, the mark until the console shows 0, then 0. libtests `r_audio_phase`: 400 loads under an `nmiSet` callback, 60 failures on the old driver, 0 now. A first negative control was void — a copied `linkfile` linked the NEW library — and cost an hour of doubt: a control ROM is rebuilt from sources, and its linkfile read |
| 2026-10-11 | A hex escape swallowed the letters after it: `"\x7Fw"` gave one byte, 0xC0, where C gives 0x7F then `w`. cproc's `hexval()` took every letter a to z as a digit (`g` = 16, `w` = 32…), so the escape ran on to the first non-letter and the value was whatever the sum left in a byte. Inherited from upstream, which introduced it in `19b6342` (2026-04-24, carried here as a backport) and fixed it in `7e9a684` (2026-05-02). Silent: no diagnostic, a wrong string in ROM | a libtests vector for the new `asm_textRun`, whose string ended in `\x7Fw`: the test read 0x00C0 in the tilemap buffer where it expected 0x7F; the generated `.ASC` line showed the compiler, not the routine | cproc `b2e4205` (`hexval` accepts 0-9, a-f, A-F); compiler check `hex_escape_stops`. The review of the 97 upstream commits since our merge-base that followed found no other silent defect on our target |
| 2026-10-11 | A string literal handed to a plain `char *` was read from the wrong bank: `u8 rd(char *s, u16 i) { return s[i]; }` called with `"WXYZ"` returned 0x7E for the Y. A literal is ROM data in an asset bank and only a read through a `const` pointee is far; C types the literal `char[]`, so no cast was needed to lose the bank. The link guard said OK: it sees a bank-blind read that names its symbol, not a pointer that travels. `KNOWN_LIMITATIONS.md` said this family "cannot ship silently" | writing the compiler check of the backported `*"a"` fix: its generated code read the literal with `lda.w`, which led to `"abc"[i]` (refused at link) and then to the parameter case, tried on a ROM with `luna state --peek` | cproc `7e6a4e5`: a literal is `const char[]`, the implicit loss of const is the existing error; checks `deref_string_literal`, refusals `literal_to_plain_pointer`, `store_to_string_literal`. Library and 86 examples compiled unchanged |
| 2026-10-15 | A loop counter whose address is taken read 0 after `for (i = 0; i < 3; i++)`: the step stores the new value twice (`lda S / inc a / sta S / sta 2,s`) and the `peephole_loop_x` rule, which entered on 2026-10-12, kept `sta 2,s` with a stale A. Shipped in v0.50.0 (`v0.50.0:compiler/PINS.md:50`); the fix is in `[Unreleased]` only. Added to this log on 2026-10-17 by the 1.0 audit (06-2): it had been fixed without a row | `difftest_stmt.py` seed 105, found while fixing another peephole case | qbe `42461f9` (`fb429433`): the rule refuses a loop where a line after the step reads A before writing it; compiler check `loop_x_counter_home` |
| 2026-10-17 | A variable-length array compiled without a word: `Oalloc` with a run-time size got a fixed 2-byte frame slot, and a function filling the array wrote over the return address. A `const` variable as the length is a VLA in C, so the likely form in a game is `static const u16 N = 4; u16 a[N];`. `__STDC_NO_VLA__` was not defined | 1.0 audit, compiler expert (04-1), reproduced on luna | cproc refuses the declarator, the driver defines `__STDC_NO_VLA__`, QBE refuses a run-time-sized alloc; refusals `negative/vla`, `negative/vla_const_length`. 85 example ROMs identical |
| 2026-10-18 | A SNESMOD sound effect that does not fit in the SPC RAM left by the module is copied over the echo buffer: the driver's `CMD_LOADE` takes the next address after the module and never compares it with ESA. With pollen8 (echo at `$8F00`, EDL 14) the third of five effects started at `$8E00` and the next two at `$A07E` and `$A604`, inside the echo | merging `snesmod_sfx` into `snesmod_music` (examples rationalisation): the effect directory at `APU:0300` read on luna after loading all five | open: the merged example loads the four that fit and says why; `KNOWN_LIMITATIONS.md` 🔴 entry. A check in the lib needs the module's end and the echo's start; SNESMOD is frozen after 03-4 and 03-6 (owner, lot 0 (d)), so the fix is the owner's call; deferred by the owner on 2026-10-18 — measurement, root cause, fix options and test plan in `.claude/notes/chantiers/snesmod_effect_overflow.md` |
| 2026-10-31 | The dynamic engine drains up to 7 frames of 32x32 in its NMI hook, with no budget and before the OAM DMA: in a 7-frame VBlank the OAM DMA runs past the blank and is lost (127 of 140 VBlanks), and the VRAM queue flushed after it loses its row and column from 6 frames on (`dyn16` of `devtools/slotbench`) | luna memory trace, writes outside the blank | fixed 2026-12-01: a byte budget per VBlank, the queue a ring (fixture `stress/dyn_budget`, `.claude/notes/tech/dynamic_sprite_budget.md`) |
| 2026-10-31 | `oamDynamic32Draw` has no bound on `oamnumberspr0`: a 17th and 18th sprite read past `lkup32idT` and `lkup32idB` and end on the wrong tiles, with no diagnostic (`dyn18`, 8 strips of 8) | `devtools/slotbench`, VRAM read back | fixed 2026-12-01: every draw bounded, a refused sprite is not drawn and counted in `oam_dynamic_refused` (fixture `stress/dyn_budget`) |
| 2026-11-25 | `rngNext()` returned 0 forever when called before `consoleInit()` or `rngSeed()`: `rand_seed` starts at 0, the LFSR's fixed point. Found by the audit of functions that depend on an Init (after `isPAL`, `294fbb3c`); the others read (`console_brightness`, `mosaic`, `colormath`, `window`, `mode7` scales, `text` cursor) have a usable zero state or set it in their own call | fixture `libtests_rng_preinit`, negative control `r_nonzero` 0 | fixed |
| 2026-11-25 | `isPAL()` before `consoleInit()` gave 0 on a PAL console; the fix `294fbb3c` had no pre-Init fixture | fixture `libtests_ispal_preinit` (PAL region), negative control `r_ispal` 0 with the old code | fixed |
| 2026-12-01 | The dynamic engine's NMI hook sent its batch of up to seven entries last first: two entries for the same VRAM slot in one batch ended with the older frame. The `dyn16` slots of `devtools/slotbench` ended with 1 strip (mix) and 2 strips (burst) not on the frame asked, on luna v1.44.0; whether by the order or by bytes lost outside the blank is not separated (hypothesis: both) | reading while fixing the budget, then the bench | fixed 2026-12-01 with the budget: the hook sends oldest first and stops at the first entry that does not fit (fixture `stress/dyn_budget`, r_bad) |
| 2026-12-01 | `oamDynamic16Draw` (64 slots) and every draw past the 128th OAM entry of a frame had no bound either: a 65th 16x16 sprite read past `lkup16idT0`, a 129th draw wrote into the OAM's high table (30 wrong entries or high-table bytes in the fixture) | code reading, then fixture `stress/dyn_budget` (r_oam) | fixed 2026-12-01, with the 32x32 bound |
| 2026-12-01 | Under `OBJ_SIZE16_L64` and `OBJ_SIZE32_L64`, a small dynamic sprite (an `OBJ_SMALL` metasprite: 16x16, resp. 32x32) gets the large size bit: `oamDynamic16Draw` takes its large path whenever the 16x16 pool is the large one (`spr16addrgfx` = `spr0addrgfx` outside `OBJ_SIZE16_L32`), `oamDynamic32Draw` always sets it; the PPU then draws it 64x64 | code reading (not run) | open |

## Campaign closed — 2026-10-05

The hunting campaign the plan of 2026-10-03 required before the window
(the eight audit reports of 2026-10-03, the header-by-header reading, the
tools pushed further) ends today: every owner-independent finding of
`.claude/notes/reviews/2026-10-03_audit/2026-10-04_reste_a_traiter.md` is
closed or handed to its owner (bus factor, assets, the five-argument
functions, the console session). The table above holds the defects it
found; the last four are dated today. **The fourteen-day window of
criterion 7 opens today and closes no earlier than 2026-10-19**, and it
restarts at every new row. The weekly effort it requires is the paragraph
at the top of this file; the first weekly line is due by 2026-10-12.

**Restarted 2026-10-07** by the `DECLARE_ANIM_CLIP` row: the window now
closes no earlier than **2026-10-21**.

**Restarted 2026-10-08** by five compiler rows, all found by the
differential test written that day (`testing/difftest.py`; 192 000
expressions clean after the fixes, the 86 example ROMs byte-identical
before and after): the window now closes no earlier than **2026-10-22**.
Two more rows the same day from `testing/difftest_stmt.py` (programs:
loops, arrays, a struct, pointers; 120 000 programs clean after the fixes,
ROMs still byte-identical), and a second loud one: the compiler's own Kl
invariant stopped the build on `a[x & 7]` with a long `x`.
A sixth defect of the same day is loud and has no row: `qbe` never returned
on a 16-bit multiply by a constant of 31 bits (`(s16)2141188073UL * x`),
held by seed 5728 of the gate.

**Restarted 2026-10-17** (1.0 audit, 06-2). Three facts the window above
ignored: the 2026-10-15 row was missing; week 2 (due by 2026-10-14) has no
line, and a week without a line restarts the count; and the VLA row of
today. The window now closes no earlier than **2026-10-31**, provided a
weekly line is written by 2026-10-24 and 2026-10-31.

### Weekly effort

| Week | Date | (a) suites | (b) header read | (c) partners |
|---|---|---|---|---|
| 1 | 2026-10-07 | `make clean && make`, `make tests` green; `--coverage --power-on random=2026`: 84 OK / 2 INPUT-DEP / 0 dead of 86; `make luna-bench`: 0 bug; `make hardware-preflight`: 26 of 26 rows; `make test-pal` **failed** at its last step (the PAL-header manifest path still assumed the harness three levels deep, wrong since the move of 2026-10-05, `75d0d942`) — a loud recipe fault, fixed, then green (84 OK / 2 INPUT-DEP, 6 + 1 manifests) | `anim.h`: one defect (row above), one cost figure five to seven times too low, re-measured | luna's reply to the v1.33.1 report answered 2026-10-06, pin v1.34.0; nothing new from rag-partner |


## The hunting campaign

Opened 2026-10-03. The fortnight starts the day it closes.

| Step | State |
|---|---|
| The eight audit agents, reports in `reviews/2026-10-03_audit/` | done 2026-10-03 (examples report pending at the time of writing) |
| Header-by-header reading, promise of the header against the body of the function | to do |
| Existing tools pushed further | done 2026-10-03: seeds 7, 42, 1337 (and the testing auditor's 2, 42, 31337, `ones`): 89/89 alive, images 89/89; `make test-pal` 89/89 + 241 vectors; `make luna-bench` 34 ok, 0 bug, 55 suspect (static screens). Nothing found by them; `make test-sanitizers` and `make fuzz` not rerun (CI runs them) |

**Campaign closed:** not yet. **Fortnight ends:** not started.

## Headers read against their code

The "doc against code" read of criterion 7's window (one header a week,
oldest first). The library audit of 2026-10-03 read them all; later reads
replace the date.

| header | last read |
|---|---|
| `anim.h` | 2026-10-07 (weekly read: one defect, one wrong cost figure) |
| `apu.h` | 2026-10-03 (library audit) |
| `asset.h` | 2026-10-03 (library audit) |
| `audio.h` | 2026-10-03 (library audit) |
| `background.h` | 2026-10-03 (library audit) |
| `collision.h` | 2026-10-03 (library audit) |
| `colormath.h` | 2026-10-03 (library audit) |
| `console.h` | 2026-10-03 (library audit) |
| `debug.h` | 2026-10-03 (library audit) |
| `dma.h` | 2026-10-03 (library audit) |
| `dsp1.h` | 2026-10-03 (library audit) |
| `fixed32.h` | 2026-10-03 (library audit) |
| `gameloop.h` | 2026-10-03 (library audit) |
| `hdma.h` | 2026-10-03 (library audit) |
| `input.h` | 2026-10-03 (library audit) |
| `interrupt.h` | 2026-10-03 (library audit) |
| `lzss.h` | 2026-10-03 (library audit) |
| `map.h` | 2026-10-03 (library audit) |
| `math.h` | 2026-10-03 (library audit) |
| `mode7.h` | 2026-10-03 (library audit) |
| `mosaic.h` | 2026-10-03 (library audit) |
| `object.h` | 2026-10-03 (library audit) |
| `panel.h` | 2026-10-03 (library audit) |
| `profile.h` | 2026-10-03 (library audit) |
| `registers.h` | 2026-10-03 (library audit) |
| `sa1.h` | 2026-10-03 (library audit) |
| `scene.h` | 2026-10-03 (library audit) |
| `snesmod.h` | 2026-10-03 (library audit) |
| `sprite.h` | 2026-10-03 (library audit) |
| `sram.h` | 2026-10-03 (library audit) |
| `superfx.h` | 2026-10-03 (library audit) |
| `system.h` | 2026-10-03 (library audit) |
| `text.h` | 2026-10-03 (library audit) |
| `tile.h` | 2026-10-03 (library audit) |
| `types.h` | 2026-10-03 (library audit) |
| `video.h` | 2026-10-03 (library audit) |
| `window.h` | 2026-10-03 (library audit) |

