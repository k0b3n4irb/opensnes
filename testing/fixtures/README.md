# testing/fixtures — the ROMs that assert on the library, the compiler and luna

Twenty single-purpose ROM projects (a `main.c`, a `Makefile` over
`make/common.mk`, sometimes an `.asm`), gathered here on 2026-10-05 from three
roots. The root `Makefile` holds the one list (`FIXTURES_LIB`,
`FIXTURES_COMPILER`, `FIXTURES_STRESS`): `make fixtures` builds them all,
`make tests` rebuilds the asserted ones clean and runs their `test_*.py`
(`FIXTURE_TESTS`), `make test-manifests` runs the ones a luna manifest reads,
`make rom-coverage` profiles them with the corpus. A fixture's test imports
`testing/lib` (`from lib import find_luna, assert_mem`).

## Library (`libtests*`)

| Fixture | Pins | Asserted by |
|---|---|---|
| `libtests/` | console, sprite, dma, background, text, math, anim, map, audio, fixed32, collision, window, input, object, colormath, mosaic, profile, scene, tile, math_ease; 40 rows of text; the full 32 bits of `fix32Sin`; `USE_SRAM` in LoROM | `test_libtest.py` (also `--region pal` in `make test-pal`); `audio_v2.toml`, `input_pad_unplugged_*.toml` |
| `libtests_fx/` | hdma, mode7, SNESMOD, `nmiSet`, an IRQ armed before the driver boots (the first fixture has no bank-$00 RAM for the first two and boots the other audio driver) | `test_libtest_fx.py` |
| `libtests_dsp1/` | the DSP-1 commands no example calls, on luna's real firmware; SKIPs without the user-supplied `dsp1b.rom` (CI) | `test_libtest_dsp1.py` |
| `libtests_hirom/` | the HiROM map: the sram module's HiROM mapping, the bank byte of a pointer to RAM under `.BASE $C0` (a wlalink fix, 2026-09-20) | `test_libtest_hirom.py` |
| `libtests_sa1_sram/` | the sram module on SA-1: BW-RAM at `$40:0000`, writable once crt0 sets SBWE (2026-09-26) | `test_libtest_sa1_sram.py`; `d_`/`e_sa1_bwram_*.toml` power-cycle chain |
| `libtests_gsu/` | the Super FX job path: cache-resident job, RAM job, ROM job, a save while a job runs | `libtest_gsu_cached*.toml`, `f_`/`g_gsu_save_*.toml` |
| `libtests_dma_channels/` | the DMA channels the library takes: a Super FX letterbox, the game's HDMA on 2-6, the NMI's text flush and dynamic sprite uploads together; the channels' registers read back | `libtest_dma_channels.toml` |
| `libtests_console_blank/` | `consoleInit()` after `setScreenOn()` (through `textModeInit()`): the force-blank shadow follows the screen, a DMA in active display is not counted by the screen check | `libtest_console_blank.toml` |
| `libtests_rng_preinit/` | `rngNext()` before any `consoleInit()`/`rngSeed()`: the seed starts non-zero, the generator is not stuck at 0 | `libtest_rng_preinit.toml` |
| `libtests_ispal_preinit/` | `isPAL()` before any `consoleInit()` on a PAL console: it reads `$213F` itself (negative control: old code gave 0) | `libtest_ispal_preinit.toml` |
| `libtests_region/`, `libtests_region_pal/` | the region a ROM declares (header byte $FFD9, `ROM_REGION`) and the one it runs on (`isPAL()`), read back; the PAL twin includes the same `main.c` | `libtest_region_ntsc.toml`, `libtest_region_ntsc_on_pal.toml`, `libtest_region_pal.toml` |
| `libtests_bigrom/` | a 4 MB LoROM image (`ROM_BANKS=128`): a const table in bank 127 (`$FF:8000`) read back, the header size byte `$0C` | `libtest_bigrom.toml` |
| `libtests_aram/` | the sound CPU's memory. A sample loaded in steps (`audioLoadSampleBegin` / `Step`): refusals, a voice command and another load between two steps, the bytes and the directory entry read back, a load given up. The echo ring's place: refused when 48 KB of samples reach into it, accepted when they do not, a shorter delay giving memory back; the sample still loaded whole after a 12 KB ring is replaced by a 2 KB one (the driver's wait) | `test_libtest_aram.py` |
| `libtests_wram_dma/` | library copies whose source is in WRAM (the console cannot DMA from WRAM to `$2180`): `objLoadObjects()` with tables in ROM, plain C RAM, `FAR` RAM and bank `$7F`; the `tilering` staging copy with a character part in the same four places, mixed with a ROM part within each frame, every slot read back from VRAM, and the first screen in direct mode (red before 2026-12-01: the RAM tables replayed the ROM one, the RAM characters left wrong VRAM, 3 174 R6 faults) | `libtest_wram_dma.toml` |
| `libtests_snesmod/` | the SNESMOD stop / pause / fade queue and what the driver leaves of the machine | `libtest_snesmod.toml` |

## Compiler (`compiler/`)

Runtime proofs of the compiler chantiers; the pattern checks in
`devtools/compiler-tests/` prove shapes, these prove results.

| Fixture | Pins |
|---|---|
| `a6_farptr/` | the 4-byte pointer ABI: the bank byte through every lib boundary |
| `a7_32bit/` | 32-bit arithmetic: add/sub carry, mul, div, mod, shifts, signed folds |
| `assoc_widen/` | a 32-bit mask of a 32-bit 0 / 1 chosen by a one-bit test, `((a & 1) ? 1UL : 0UL) & 63`: gvn puts the 16-bit `a & 1` for the phi and its `assoccon` asserted upstream's typing on the `w` operand of the `l` and (difftest_stmt idiom seed 62339485); the ROM builds, and the values, high half included, are `a & 1` for six run-time values of a |
| `b2_far_ram/` | `FAR` objects in bank $7E with bank-honouring codegen |
| `bswap/` | the byte swap of a 16-bit word as one `xba`: `(w << 8) \| (w >> 8)` in both orders, from a FAR read and on a global in place, swept over the 65 536 values of w against the swap built without the shape and a host checksum; the shapes left alone (a signed `>>`, 32 bits, the masked idiom) still right; a branch on the swapped value; the provoked fault (`QBE_BSWAP_FAULT=1`, a `sar` taken) makes the s16 form wrong, `QBE_NO_BSWAP=1` keeps the values and loses the `xba` |
| `far_bank7f/` | `FAR` objects in bank $7F placed by assembly: every access form, `memcpy`/`memset`, no overlap |
| `c_features/` | switch forms, function pointers, struct members, the C features a game uses |
| `const_div/` | a divide or remainder of two constants folded at compile time (signed and unsigned, 16 and 32 bits, negatives, limits, a numerator folded just before): no division helper called, every value against one written by hand; INT_MIN / -1, INT_MIN % -1 and a zero divisor kept as run-time calls |
| `debug_channel/` | the debug channel to luna (nocash / WDM) |
| `digit_asset/` | assets whose names start with a digit (`1hero.png` with a metasprite table, `1hero.json`), used from C: the symbols are `asset_1hero_*`, the tile length, a palette entry, a metasprite item and the clip tables are read back on luna; a second `.json` (`walker`, last in sorted order, no `_data.as`) pins that `assets_gen.asm` builds then (red before 2026-12-01: `Error 1` on `assets_gen.asm`, then `_1hero_tiles` refused and `1hero_metasprite0` not an identifier) |
| `digit_stem/` | sources whose names start with a digit (`1unit.c`, `8bit.c`, `12.c`, `0x1.c`, `1b.c`, `0FFh.c`, `1e5.c`, `9.c`), each with string literals, a file-scope compound literal, a block-scope static, `__func__` and a file-scope static: the ROM links, every label carries `tu_<stem>` (`tu_1unit_string.2`, `k.tu_1unit`), and each unit's value is read back on luna (red before 2026-11-30: the prefix was the bare stem, which WLA-DX reads as a number, and `1unit.c` did not assemble, `Couldn't parse ".dl".`) |
| `discard_assets/` | what `wlalink -d` keeps of the asset banks: an `ASSET_SECTION` and a C `const` nothing names are not in the ROM, a referenced one, one named only through `_sizeof_label` (red without the discard counting it: the link failed on the unknown label), one named only by its bank byte and an `ASSET_SECTION_KEEP` one are, and the link's `[LD] assets nothing refers to` line names the dropped asset with its size (red with the wlalink of before 2026-11-30, which kept every SEMISUPERFREE section) |
| `discard_define/` | a `.DEFINE` written inside a section `wlalink -d` drops: `DEF_ALIAS` (`def_target`), `DEF_PLUS1` (`def_target + 1`) and `DEF_BANK` (`:def_target`), written in a section nothing names and used by another object, keep `def_target`'s section, read back on luna through the chain, the ROM linked with -d and the objects relinked without; small sources linked with and without -d: a plain alias, a calculation, a chain of two definitions, the target in a third object, a definition at file scope, a calculation in a `BANKHEADER` section (red with the wlalink of before 2026-11-30: `-d` dropped the target and wrote `$0000` / `$0001`, and crashed on the bank header) |
| `link_long_line/` | how the link reads the lines of a link file: the fixture's objects (the library's listed by absolute path by `make/common.mk`) copied into directories whose paths reach about 460 and 1 660 characters and linked again give the same ROM bytes as the short paths, and the deep ROM runs on luna; a line longer than 3 071 characters is refused with its file and line in `[objects]` (a comment line too), `[definitions]`, `[sectionwriteorder]` and `[ramsectionwriteorder]`, and a name longer than 2 047 characters on a line that fits (red with the wlalink of before 2026-12-10: a line of 255 characters or more was cut in two, `LOAD_FILE_DATA: Could not open file ".../d1_xxx"`, and the rest read as the next line) |
| `link_namespace/` | how the link resolves `prefix.label` when no such label exists: a label named from an `ISOLATED` namespaced include (`nsp.ns_target`, a reference and a calculation) reaches the global `ns_target`, with and without `-d`, and `-d` keeps its asset section; small sources linked by the test: a namespace known by a label or by a section falls back, `typo.bar` is refused in both forms with the line that says why, an isolated include with no label of its own is refused (the limit written in `compiler/PINS.md`) (red with the wlalink of before 2026-11-30: `-d` dropped `ns_target` and wrote `$0000`, and the typos linked to `bar`) |
| `pack/` | two bytes packed into a word as `lda b / xba / sep #$20 / lda a / rep #$20`: `(u8)a \| (b << 8)` with the cast or `& 0xFF`, both orders, one operand for both bytes, signed operands, globals in place, a loop counter as either byte (an index register read on 8 bits), swept twice over the 65 536 values of w against the word built with an add and a multiply and a host checksum; a mask of 127 left alone; a branch on the packed value; the provoked fault (`QBE_PACK_FAULT=1`, a mask of 127 taken) makes that form wrong, `QBE_NO_PACK=1` keeps the values and loses the 8-bit loads |
| `byte_imm/` | an immediate as wide as the accumulator: a byte store, then a second one whose value is the low byte of an address (an object, object + offset, a static, a function, a FAR object, two in a row, one through a pointer), the expected bytes read from the `.sym` file and asserted on luna with the end marker; `devtools/check_accu_width.py` clean on its text (red with the compiler of before 2026-12-08: `lda.w #tab` under `sep #$20` ran the symbol's high byte, `$00`, as a BRK, and nothing after the first store was written) |
| `d_quals/` | `volatile`, `const` and the qualifiers' codegen |
| `eq_swap/` | an equality compared from the operand the accumulator already holds (`lda.w g / and.w #$00FF / cmp T`, not `sta T0 / lda T / cmp T0`): `==` and `!=` of a FAR byte and a global byte, fused with the branch and materialised, the store kept when the operand is read again, the ordered compares `<` / `>=` left in place; 256 values of g against 256 bytes, against the same results computed without the shape and a host checksum; the provoked fault (`QBE_EQ_SWAP_FAULT=1`, an unsigned `<` / `>=` swapped) makes them wrong, `QBE_NO_EQ_SWAP=1` keeps the values and brings back the store and reload |
| `farptr_dp/` | far pointers read in their direct-page slot and stepped on 16 bits: two pointers walked in turn, a walk to the last byte of an object placed at `$7E:FFF0-$FFFF`, a const table, a plain array, a walk backwards, against a host model; the refusals (a pointer compared with the end of that object, an extern object assembly puts across `$7E:FFFF`), each turned red by its provoked fault (`QBE_FARPTR_FAULT=1`, `=2`) |
| `inline_label_cut/` | the label of a copied block cut where the assembler reads a size suffix: three levels of `static inline` copies whose 40-character cut ends in `.b`, `.w` and `.l` (repaired with a trailing `_`), values against a host model in the main loop and the NMI callback; `QBE_INLINE_FAULT=label` makes the compiler refuse the label, and with `QBE_LABEL_FAULT=noguard` as well the link fails |
| `jump_table/` | a dense `switch` as a jump table: every shape the recogniser takes (from 0, from 10, negative and wrapping, a byte, no default with phi moves, shared labels, fallthrough, a default in the middle, the value read after, in a loop indexed by its counter, on a loop counter) or refuses (three cases, sparse, 32 bits, a dense cluster in a sparse switch), swept and checksummed against a host model; one sweep in the main loop and in the NMI callback |
| `leaf_frame/` | a leaf's direct-page frame (`tcc__lf`): the same leaf in the main loop and in the NMI callback, no wrong result on either side |
| `leaf_split/` | leaves above the 20 words of `tcc__lf`, split between it and a stack frame: results against a host model, and the main loop against the NMI callback |
| `static_dup/` | two sources each defining `static u16 k` and `static u16 tag()`: the link succeeds and each reads its own (statics are emitted `name.<source>`) |

Each is rebuilt from clean before its test: a stale `.sfc` built with an
experimental toolchain once produced misleading XPASSes (a6_farptr,
2026-07-04). The clean and the build are separate `make` invocations on
purpose — this Makefile exports `-j`, and `clean all` in one command ran
both goals concurrently (clean deleted `crt0.o` mid-link).

## Examples that left the corpus (`retired_examples/`)

Eight examples left `examples/` before 1.0. Three in the examples review
(2026-10-15): they duplicated another example for a reader, but tests and
comparisons read them. Five in the assets rework (2026-10-19): chip boot
diagnostics and ROMs that ask the console a question, which a reader does not
need but the luna manifests and the console protocol
(`docs/HARDWARE_VERIFICATION.md`, rows 23, 25 and 26, by their path here) do. They are built by `make fixtures` and profiled by `make rom-coverage`
like the others; nothing of them is in the user documentation.

| Fixture | Read by | Its example now |
|---|---|---|
| `tiled/` | `dma_tiled.toml`, `movement_tiled.toml`; `devtools/twinbench` (PVSnesLib's maps/tiled) | `maps/map_scroll` (the same Tiled pipeline) |
| `metasprite/` | `footprint_metasprite.toml`, `input_metasprite.toml`, `oam_metasprite.toml`; twinbench (PVSnesLib's MetaSprite); the `anim.h` cost figure | `sprites/sprite_sizes`, `sprites/aseprite_pipeline` |
| `snesmod_music_large/` | `audio_snesmod_music_large.toml`, `input_snesmod_music_large.toml`; `audio_regress.py` | `audio/snesmod_music` (one call loads a soundbank of any size) |
| `mode6/` | `backgrounds_mode6.toml`, `backgrounds_mode6_card.toml`; protocol row 23 (the hi-res offset-per-tile question, `mode6_card.png`) | `backgrounds/mode2` (offset-per-tile in Modes 2 and 4) |
| `sa1_hello/` | `coproc_sa1_hello.toml` (the SA-1 boot and I-RAM handshake) | `chips/sa1_starfield` |
| `sa1_save/` | `h_sa1_save_boot1.toml`, `i_sa1_save_boot2.toml` (BW-RAM kept across a power cycle); protocol row 25 | the SA-1 tutorial, "Saving to BW-RAM" |
| `superfx_hello/` | `coproc_superfx_hello.toml`, `coproc_superfx_vectors.toml` (GSU boot, SRAM, FMULT) | `chips/superfx_3d` |
| `superfx_save/` | `j_gsu_save_boot1.toml`, `k_gsu_save_boot2.toml` (Game Pak RAM kept across a power cycle); protocol row 26 | the advanced Super FX tutorial, "Saving" |

## luna stress ROMs (`stress/`)

Hardware corners that pin luna itself: see [`stress/README.md`](stress/README.md).

## Bench (`benchrom/`)

Not a test: the cycles-per-call instrument of the C1 audit
(`lib/ARCHITECTURE.md`) and the far-deref cost of B2 (`benchrom/b2_deref/`),
run by hand with each directory's `bench.py`. Not in the fixture lists.

Build artifacts (`*.sfc`, `*.sym`, `*.o`, `*.wrap.asm`, `.opensnes_config`)
are gitignored; only sources, Makefiles, tests and manifests are tracked.
