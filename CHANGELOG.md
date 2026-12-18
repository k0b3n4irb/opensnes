# Changelog

All notable changes to OpenSNES are documented in this file.

## [Unreleased]

### Added
- feat(lib,build): the WRAM bank of the apustream module's buffers is chosen at build time (`APUSTREAM_BANK`, `make/common.mk`, `docs/tools/build.md`): `7E` (the default, above `$2000`, unchanged) or `7F`. The library ships the module assembled twice, `lib/build/<flavour>/apustream-asm.o` and `lib/build/<flavour>/bank7f/apustream-asm.o` (the source takes `APUSTREAM_BANK` for its three RAM sections, the data bank its routines set and the HDMA table bank; any other value fails the assembly); the link takes the one named, a subfolder keeping the second out of the module list, and the knob is in the build's configuration stamp. In `$7F` the module takes `SLOT 3`, the slot `docs/tutorials/far_ram.md` gives a project's own `$7F` buffers, so the linker places the two apart (a project buffer pinned at `$7F:1000` moved the module around it). The default ROMs are byte for byte the same (`apu_stream`, `apu_order`). Fixture `testing/fixtures/stress/apu_order7f`: the `apu_order` program with `APUSTREAM_BANK := 7F` and a 4 KB project buffer in `$7F`, checked after the stream; 58 orders, the stream's bytes, `r_bank` `$7F` (and `$7E` in `apu_order`). Two faults turn it red: the HDMA table bank left at `$7E`, the `$7E` object linked for `7F`.
- feat(lib): orders to the driver while the apustream module streams (`snes/apustream.h`). `apuStreamOrder(b0, b1, b2)` queues three bytes (8 orders at most), `apuStreamOrders()` counts those not yet taken. The vblank part writes the oldest one to `$2140-$2143` while HDMA is idle (`$FF` on `$2143`, the bytes, then the code, `$C0` or `$C1` by turns), ahead of the queued entries and their tick guards; the receiver takes the code it awaits once, the bytes read between two reads of it, flips bit 6 of the `$F7` it publishes (the acknowledge: the stream's acknowledge already ignored that bit) and hands the bytes to the driver at the new `DRIVER ORDER` point; until the acknowledge comes the CPU writes the same order again each vblank, which the receiver ignores once taken. A vblank the receiver misses, deaf in its tick, is followed by a frame whose HDMA writes nothing (no commit, as after a late frame), so the order stays on the ports; at the end of the vblank part a second order goes out if the first was taken already. The stock receiver adds byte 2 to the APU RAM byte at `b0 | b1 << 8` (a stand-in for the tests). Its start-up code, run once, moved to `$0300` (where destinations may begin, overwritten harmlessly once the stream runs) and leaves `$0200-$02FF` to the resident code: 192 bytes, 64 free, the assembler refusing more than 256 (`SIZE 256`); the order handler took 44 bytes, 13 more than the page had. Direct page `$02-$14` (`$15-$16` in the bench's log build). Measured on luna (`devtools/apustreambench run.py order`, four tick phases, the stream kept running), delay in frames from the request to the vblank the receiver took it in: an order every frame, NTSC, tick work 2 860 cycles, 1 for 87 to 92 % and 2 for the rest; 7 000 cycles, 1 for 67 % and 2; PAL, 2 860 cycles, all 1; 7 000 cycles, a receiver deaf at the end of every vblank part takes one a frame at most and the queue fills (up to 15 frames and more); bursts of three every 30 frames, 1 to 3 (NTSC), 1 to 6 (PAL, 7 000). No order lost nor taken twice in the 48 runs (counted by the CPU, the receiver's log and one APU RAM cell an order). The vblank part ends by line 240 in NTSC with an order a frame (238 without), up to 850 dots more. Throughput without orders unchanged: NTSC over 30 phases 52.8 then 52.5 frames (2 860 cycles), 70.1 then 69.2 (7 000); PAL over 80 phases of a whole tick period 83.7 then 85.3 and 100.8 then 97.5, inside the spread of a control (the old receiver padded to the new size: 87.8, 97.1), the larger upload alone moving the tick's phase. Fixture `testing/fixtures/stress/apu_order` (NTSC, and PAL by `testing/manifests/stress_apu_order_pal.toml`): 58 orders, every one taken once, the stream's bytes right; three faults put in one at a time each turn it red.
- feat(lib): work done while the main thread waits for the NMI (`snes/system.h`, three macros, no function call, no crt0 change). `vblankArm()` raises `vblank_flag` ("the main thread is ready": the NMI does its VBlank work whenever it comes), `vblankPassed()` is true once that NMI has done it, `vblankWaitArmed()` waits for it on the flag alone, a busy loop with no `wai` (a `wai` after a test of the flag sleeps a whole frame when the NMI lands between the two). The header states the rules: between `vblankArm()` and the NMI the main thread touches nothing the NMI uploads and calls nothing that waits for the VBlank, a slice loop reads the scanline before the flag, and the `nmiSet()` callback then interrupts arbitrary main-thread code, so it follows `nmiSetLag()`'s rules. cc65816 compiles them to one store, and one 8-bit load and test (`lda.w vblank_flag`) a test. Fixture `testing/fixtures/stress/vblank_armed` (NTSC, and PAL by `testing/manifests/stress_vblank_armed_pal.toml`): 224 frames whose own work ends up to two scanlines before the NMI, then slices: with `vblankWaitArmed()` 0 late frames; slices then `WaitForVBlank()` 63 late (NTSC) and 50 (PAL), all lag frames; `vblankArm()`, slices, then `WaitForVBlank()` 73 and 58, none counted as a lag frame; the same 448 slices in the three forms. The header comment of `vblank_flag` no longer says "do not write": it says write it only through `vblankArm()`.
- feat(lib): the `apustream` module (`snes/apustream.h`, `apustream.asm`, `apustream.c`, the receiver `apustream_recv.spc700.asm` assembled by the lib build) sends data to APU RAM by HDMA during the picture: three channels in indirect mode write a row of three bytes to `$2140-$2143` on every line (a pair, a single, the row number), the receiver stores the rows it awaits and acknowledges them, and every frame the CPU points the channels at the first row not received, so a late frame replays rows instead of losing them. Entries of 1 to 63 rows go in a 64-place queue with a tick guard checked on the CPU (`apuStreamPush(entry, tick)`); `apuStreamVblank()` runs in the vblank (NMI callback or right after `WaitForVBlank()`), `apuStreamUpdate()` during the picture. Three table regions (the one shown is never written), a fallback table in the other ROM bank, sequence numbers never reused while the receiver may have seen them, V checked before the commit. Measured on luna with `devtools/apustreambench` (`make bench-apustream`), against the probe it comes from, on the same generated 23 KB stream: the vblank part ends by line 236 in NTSC, about 1 050 dots (4 200 master cycles, three lines; 1 431 dots measured less the 382 of the measure itself); 30 of 30 sweep runs and 8 of 8 tick-guard runs with APU RAM equal to the stream; under the guard 102 to 105 bytes a frame and an entry opened at most 8 ticks after its threshold (the probe: 102-104 and 7; 5 to 8 from one build of the module to the next, as its code moves against the tick). The bytes a frame depend on the receiver's tick phase (NTSC without tick work 365 to 418 over eight phases, PAL 479 to 590; PAL with 2 860 SPC700 cycles of work a tick, 146 to 590); the probe's single-phase figures fall inside those ranges but for NTSC 1/2 and 1/5 late frames with a short tick (264 and 359 against at most 245 and 343). Built with sequence numbers crossing the `$8000` rebase mid-stream: same bytes, same throughput. `apuStreamInit()` switches the channels on from the main thread, in a vblank, on an empty table: the vblank part writes neither `HDMAEN` nor `hdma_enabled_state`, masks IRQs from its V read to its last channel write, and commits nothing when the acknowledged slot falls outside its table; `apuStreamLoadReceiver()` reports a failed upload (2) or jump (4). The receiver reads its timer on every way out of a header, so a header code left on port 3 (a table's last line, a stream stopped on one) never stops its tick (`apustreambench stop`: 0 ticks in 120 frames with the first receiver, 100 in NTSC and 120 in PAL now). The receiver has a marked point for a driver's own tick work. Example `examples/audio/apu_stream` (16 000 bytes to `$2000`, 41 frames in NTSC, 115 in PAL; it calls every function of the header), manifests `audio_apu_stream` and `audio_apu_stream_pal` (APU RAM: head, an entry boundary, tail, the byte after the end). Measured on luna only.
- feat(tools): `opensnes-apustream` (`pack`, `inspect`) cuts a file into the module's entries: up to 189 bytes each, the last one starting up to 2 bytes early rather than writing past the file, `--aram` (refused below `$0300`: the receiver's direct page and code, the SPC700's registers at `$00F0-$00FF`), `--ring` (no entry across the ring's end, two laps share their header records), `--header-bytes 4|3` (the pad byte is never read: the bench gave the same bytes and throughput with 3; 4 stays the default, the saving is under 1 %), ROM parts of at most 32 KB with their records; writes `<stem>.aps`, `<stem>_data.as` (the `ApuStreamEntry` table) and `<stem>.inc`. Golden tests replay every pack into a model of APU RAM.
- feat(lib): `apuSend3(src, count, index, mask, done)` (`apu.h`, assembly in `apu.asm`, section `.text.apuSend3`: a ROM that does not call it does not link it) streams data to a program of one's own on the SPC700 while it runs, three bytes an exchange: the bytes on `$2141`-`$2143`, then the index on `$2140`, the next exchange after the echo, the next bytes read while the SPC700 takes the current ones; `done` accepts a driver's "finished" byte on the last exchange; every wait bounded (65 536 polls, at least 0.2 s), callable from an NMI callback (asked by a user of the SDK). Measured on luna against the receiver loop the audio tutorial now recommends (43 SPC700 cycles an exchange): 931 master cycles an exchange from SlowROM, 917 from FastROM (NTSC; 941 and 915 PAL), against 1 865 and 1 639 for a plain C loop; 21 BRR blocks of 9 bytes take 16.4 % of an NTSC frame, 13.9 % of a PAL one, and the SPC700 sets that pace. Reading the next bytes before the echo saves 250 master cycles an exchange (1 180 without). `testing/fixtures/stress/apu_send3`: the bytes and the index of every exchange read back from APU RAM (masks 0xFF, 0x03, 0x01, 0x0F, the index wrap, count 0 and 1, 300 exchanges from ROM bank 7, FAR RAM, `done` on the last exchange only, a driver that stops answering, a send from an `nmiSetLag()` callback beside a check of the main thread's scratch, a receiver that reads port 3 first); each of eight faults put in the routine turns it red, and it passes built LoROM, HiROM, FastROM and SA-1.
- feat(lib): the VRAM queue sends on lag frames, when the game says so. A main loop that waits for the VBlank, flushes, then computes for three frames used one VBlank in three: on the two others the NMI finds the main thread busy and does no VBlank work. `vramQueuePublish()` marks the entries queued so far as ready (one 16-bit store of the count); `vramQueueFlushLag(line)`, called from the game's `nmiSetLag()` callback, sends the published entries not yet sent that end before scanline `line`, on DMA channel 7, with `vramQueueFlushUntil()`'s budget (`VRAM_QUEUE_LAG_COST` 184 bytes for the routine up to its first transfer, 1 454 master cycles measured), and only advances `vram_queue_sent`: the count, the cost and the entries stay the main thread's, which may be in the middle of a push. `vramQueueFlush()` and `vramQueueFlushUntil()` start after what lag frames sent and cancel the publication with their first store, before they read anything, so a lag frame that lands inside them (inside `vramQueueFlushUntil()`'s compaction too) sends nothing. `vramQueueReclaim()` drops the entries lag frames sent and gives back their slots and cost (`vramQueueFree()`, `vramQueueCost()`) in the same loop turn, for budget-guarded pushes, through `vramQueueFlushUntil()`'s compaction; it touches no PPU register. `vramQueueClear()` empties the queue, publication included. Channel 7: no main-thread path of the library uses it once the NMI runs (crt0's boot OAM upload comes before), and its other users run inside the NMI handler, one after the other. Lag frames send nothing after `setScreenOff()` (the library's record of force blank; a `REG_INIDISP` written by hand is not seen) and nothing outside the vertical blank (HVBJOY). The contract while a publication is pending is in `snes/vramqueue.h` and the DMA tutorial: a published source is complete and stays so, published tiles may reach VRAM before that turn's OAM and scroll, the main thread writes no VRAM itself with the screen on, uses no DMA channel 7 and latches no H/V counter, and empties the queue with `vramQueueClear()` rather than `vram_queue_count = 0`. Opt-in: no crt0 change, nothing changes for a project that never publishes; `vramqueue` now depends on `console` (`console_force_blanked`), and the queue's RAM grows by 4 bytes. Measured on luna with 128-byte entries: 3 200 bytes (25 entries) sent on one NTSC lag frame, a whole 32-entry queue (4 096 bytes) on one PAL lag frame. Added cost, six 128-byte entries a call, SlowROM: about 200 master cycles a `vramQueueFlush()` (10 479 to 10 682), about 520 a `vramQueueFlushUntil()` that sends them all (11 784 to 12 304); libbench row `vramq` 10 558 to 10 717. `vramQueueReclaim()`: 1 367 master cycles with nothing sent, 5 418 dropping three entries of six. Fixture `stress/vram_lag` (NTSC, and PAL by `testing/manifests/stress_vram_lag_pal.toml`): lag NMIs inside `vramQueuePush()`, `vramQueueFlushUntil()` and `vramQueueReclaim()`, VRAM and the order of the entries checked exactly; each of fourteen guards taken out alone turns it red.

### Changed
- perf(compiler): a call's release waits for the next release (qbe `5526eee`, `peephole_pop_defer` in `relax_branches`). After each call the arguments were released at once (`tsa / clc / adc.w #N / tas`, with `tax` … `txa` around it for a result, or `plx`); when the same straight line of code reaches another release (the next call's, or the frame's at the return), the first now goes and its bytes are released with the second, the stack reads between them adjusted by the bytes that wait. Refused across a label, a branch, a transfer of S, any instruction outside a closed list, or when what the release left in A, X or the flags is read; at most 128 bytes wait. Examples and library: 1121 releases gone, the `.text` of the 67 example ROMs 6 091 bytes shorter (264 075 to 257 984), all 67 ROMs change; libbench `scroll` 5 % faster (27 349 to 25 980 master cycles), `frame`, `world`, `worldo` 0.2 to 0.3 %. `QBE_NO_POP_DEFER=1` turns it off (byte-identical ROMs); checks `pop_defer`, `pop_defer_off`.
- perf(compiler): two stack releases in a row are one (qbe `c265f38`, `peephole_pop_merge` in `relax_branches`). The release of a function's last call and the release of its frame were two `tsa / clc / adc.w #N / tas` one after the other (or `tax` … `txa` around them, or a `plx` then one): they are one add now. The exact cases are taken always; those that leave X different (`plx` with a V release, `R` then `plx`) only when X is dead after (`rtl`, or a write of X). A label or any instruction between refuses. Examples and library: the `.text` of the 67 example ROMs is 624 bytes shorter (264 699 to 264 075), 51 ROMs change; each merge saves 5 to 13 CPU cycles where it runs (`apu_stream` streams its 16 000 bytes in 31 frames instead of 32). `QBE_NO_POP_MERGE=1` turns it off (byte-identical ROMs); checks `pop_merge`, `pop_merge_off`.
- perf(compiler): a conditional jump to a bare return is the return (qbe `0b47f44`, `relax_branches`). A triple `bxx + / jmp @L / +` (or `bra @L`) that the short-branch sweeps left long, `@L` a block that is `rtl` alone, becomes `bxx + / rtl / +`: the middle runs only when the branch is not taken, so the return takes the jump's place (3 bytes against 5, 4 with a `bra`, and the jump's 3 cycles). A triple the sweeps shorten (2 bytes) is never touched: the rewrite runs after their fixed point, and the sweeps run again for what it brings within reach. Examples and library: the 4 triples left (0 after); the C code of the example ROMs is 8 bytes shorter, 3 of 67 ROMs change. `QBE_NO_TAIL_RTL=1` turns it off with the unconditional part; checks `tail_rtl_cond`, `tail_rtl_cond_off`.
- perf(compiler): a jump to a bare return is the return (qbe `ddaa17f`, `relax_branches`). An unconditional `jmp` / `bra` to a block that is `rtl` alone, or `txa` / `tya` then `rtl`, becomes a copy of that block: `rtl` is 1 byte and 6 cycles where the jump cost 2 or 3 bytes and 3 cycles more; a jump to a jump made such a copy is taken too; a block left with no way in stays (none met on the corpus). The middle of a conditional triple `bxx + / jmp @L / +` is not taken, nor `lda #k / rtl` (longer than the jump; every such block reached by one jump is also reached by the fall-through). Examples and library: 75 jumps (57 to `rtl`, 18 to `txa` / `tya` + `rtl`); the C code of the example ROMs is 347 bytes shorter, 56 of 67 ROMs change. `QBE_NO_TAIL_RTL=1` keeps the jumps; checks `tail_rtl`, `tail_rtl_off`.
- perf(compiler): a switch leaf is one compare, and a compare repeated across one branch is dropped (cproc `7b62ab6`, `casesearch`; qbe `97cbf4f` and `d26e3be`, `relax_branches`). A node of a switch's compare tree with no child tested `<` after its equality although both ways led to the default: it now branches on the equality alone. A `cmp`/`cpx`/`cpy` of an immediate or a stack slot identical to the compare before it, with only labels nothing else names and at most one conditional branch between, recomputed the flags it already had: it goes (a compare of memory stays, a `volatile` global may change between the two reads) (an inner node of a switch tree, `cmp #k / beq @case / cmp #k / bcc`). Examples and library: 47 repeated compares, 0 left; the C code of the example ROMs is 166 bytes shorter (-127, -39), 12 of 67 ROMs change, WRAM and audio baselines unchanged. `windowSetLogic` is a compare tree again instead of a jump table (the tree has fewer compares, the density test refuses the table): 220 bytes instead of 256, 1 103 master cycles a call on average over its six cases instead of 1 116, worst case 1 242 instead of 1 244 (luna). `QBE_NO_CMP_REPEAT=1` keeps the compares; checks `switch_leaf_eq`, `cmp_repeat`, `cmp_repeat_off`, `cmp_repeat_ref`, `cmp_repeat_sym`.
- perf(compiler): a jump to the next instruction is dropped (qbe `e8525cc`, `relax_branches`). A `jmp`, `bra` or conditional branch whose target is reached through lines that emit no byte (labels, comments, `.ACCU`/`.INDEX`) lands where the processor goes anyway; the empty branch of an `if` and a `switch` default placed after its last test left 53 of them in the examples and the library, 55 go with the branches they freed. The C code of the example ROMs is 132 bytes shorter, 34 of 67 ROMs change. `QBE_NO_JUMP_NEXT=1` keeps them; checks `jump_next`, `jump_next_off`.
- perf(compiler): a local jump within reach is a `bra` (qbe `7066154`, `relax_branches`): two bytes instead of three, under the exact bounds of the short branches (127 forward, 128 back). The back end wrote every local jump as `jmp @label`; on the examples and the library 1203 of 1809 become `bra`, 8 more conditional triples come within reach, and the C code of the example ROMs is 1355 bytes shorter (0.67 %). `QBE_NO_BRA=1` turns it off.
- perf(compiler): a conditional branch over a near target is short in more places (qbe `0f09996`, `relax_branches`). The pass decided in one sweep, counting every `bxx + / jmp @L / +` further on as five bytes though it shortened it next, and kept 3 to 4 bytes of margin below the reach; it now sweeps the function until nothing more shortens, and its limits are exact (127 bytes forward, 128 back, on an upper bound of every instruction). Examples and library: 493 long triples before, 451 after, 3 bytes and 3 cycles a taken branch each (textPrint, the audio module, collisions, atan2_8, mode2, rpg, shmup, blocks among them). The assembler still refuses a branch out of reach. `QBE_SHORT_ONE_PASS=1` is the old pass, `QBE_SHORT_FAULT=1` the provoked fault (the link refuses a 128-byte forward branch); checks `short_branch_fixpoint`, `short_branch_fixpoint_off`.
- perf(compiler): two bytes packed into a word, `(u8)a | (b << 8)` (or `& 0xFF`, either order), are `lda b / xba / sep #$20 / lda a / rep #$20`: five instructions instead of seven and no scratch slot (qbe, `mark_pack`). `QBE_NO_PACK=1` turns it off (byte-identical output); fixture `testing/fixtures/compiler/pack`, checks `pack`, `pack_off`.
- perf(compiler): a loop whose condition reads a global bound (`i < n`, n a plain global) tests at its bottom, re-reading the bound there (qbe, `rot_load_ok`): one `jmp` less a turn when the bottom branch reaches the body, one cycle less otherwise. A volatile or far bound is not copied. `QBE_NO_ROTATE_LOAD=1` turns it off; checks `rotate_load`, `rotate_load_off`.
- perf(lib): `apustream` in NTSC lets the receiver re-arm after its tick: 30 to 46 % fewer frames for the same stream when a driver does tick work. In NTSC the 50 Hz tick moves about 52 lines a frame against the picture; until now, once the tick's work had made the receiver miss the header of the entry in flight, the rest of the picture carried nothing. `apuStreamUpdate()` now reads where each picture stopped (the rows received against the first line of every slot of its table), fits the tick's period and phase from those stops on the frame counter, and predicts the line where the tick falls in the next picture; `apuStreamVblank()` then holds the header of the slot on the ports at that line, from 3 lines before the predicted tick to 3 lines after its predicted end (a non-repeat count byte of at most 127 lines; the deafness estimate grows by 2 lines when a stop is ambiguous), so the receiver hears it once its work is done, the way the PAL head hold does at the top of the picture. Off in PAL (lib build define `APUSTREAM_RPAL`; measured without gain: 47.6 and 66.9 frames against 47.1 and 66.8). A hold on the slot the commit starts on is only written longer than the head hold the reach counts: a shorter one stopped the stream in PAL while it was tried. Measured on luna (`devtools/apustreambench`, `--perframe 400`, eight tick phases), frames to the end of the 23 KB stream: NTSC tick work 286, mean 77.4 -> 53.8 (258-338 -> 404-442 bytes a frame; with the shortest tick, 365-418 -> 460-535), longest run of empty frames 1 -> 2; tick work 700, 129.5 -> 70.4 (152-211 -> 295-348), 3 -> 3; PAL 47.1 -> 46.5 and 66.8 -> 65.6, longest run 4 -> 4; the bound a perfect re-arm would give, from the same runs: 44.0 and 57.1 (the hold starts at a slot's header, often 55 to 100 lines before the tick ends). Sweep 30/30, guard 8/8, phase 12/12 with APU RAM equal to the stream, stop and hold green. The vblank part costs more in NTSC: about 1 520 to 1 670 dots on average while it streams (1 180 before) and up to 2 320 in a frame that writes a hold (1 090 before), 2 480 with entries of one row (62 slots a table: the slot to hold is found by a binary search; a slot-by-slot walk took 3 240 and ended at line 240), the measure's 382 taken off; it ends by line 238 (236 before). New `apustreambench rearm` (in `make bench-apustream`) fails if the hold is not taken in NTSC with tick work 286 and 700 or the frames go over 64 and 90; manifests `audio_apu_stream` (`as_rmh` at least 1, 16 commits; `stream_frames` at most 36: the example takes 32 frames in NTSC, 41 before) and `audio_apu_stream_pal` (`as_rmh` 0). A hold written one slot too far, or a hold that ignores the tick's length, passes every APU RAM check; `apustreambench rearm` (ceilings 10 % over the measured frames) sees both (80 to 122 frames, and 86 to 132), manifest `audio_apu_stream` the first (41 frames); a count below 3 lines, which the second one gave before every count was bounded to 3..127, stopped the stream (APU RAM wrong in one sweep run). Measured on luna only.
- chore(tests): luna pin v1.44.0 -> v1.45.1 (`--power-on random` draws the PPU registers too, traces cover a scripted-input replay, `--poke` outside WRAM refused, `luna strict` gets R13). `boot_coldata` is now a manifest; `docs/tools/luna.md` regenerated.
- docs(lib): the audio tutorial's streaming section adds that `mov dp,a` sets no flag, so a branch after it tests the instruction before (reported by a user of the SDK, who met it in a receiver of their own). No code change.
- docs(lib): the audio tutorial's streaming section says that a receiver busy with its own work keeps the CPU of `apuSend3()` waiting, and two ways out (reported by a user of the SDK). No code change.
- docs(lib): `interrupt.h` says where the two NMI callbacks fall against the automatic joypad read (measured and reported by a user of the SDK, and read in the handler): the `nmiSet()` callback runs before the handler waits for it, so the pad functions there still give the previous read, and what it does before the read ends takes the place of that wait; the `nmiSetLag()` callback starts as the read starts, and one that waits for it takes about three lines from the main loop on every lag frame. No code change.
- docs(lib): `nmiSetLag()` no longer forbids the sprite upload outright (asked by a user of the SDK, whose picture swap falls on a lag frame). The one reason was a table half written: a game that knows `oamMemory` is complete may send it from the callback, and the header gives the conditions (a DMA channel of its own, `$2102` set to 0, no `dmaCopyOam()` / `oamUpdate()` interrupted, `oam_update_flag` still raised), with those for writing a scroll register and reading the pads there. The upload was run on luna (NTSC, a throwaway ROM whose main loop takes three frames, 544 bytes on channel 6 with `oam_update_flag` cleared): the PPU's OAM equals `oamMemory` on the lag frames, `luna strict` reports no write outside the blank over 600 frames, and without the transfer the two differ. The scroll and joypad conditions come from the source of the NMI handler and the library, not from a run. No code change.
- docs(lib): `vramQueueFlushUntil(line)` bounds its transfers by `line`, not its return, and the header and the DMA tutorial now say so. What does not fit is moved to the head of the queue after the last transfer and before the call returns. Measured on luna (NTSC, 128-byte entries): about 1 000 master cycles an entry left in SlowROM (918 to 1 082), 850 with `USE_FASTROM` (802 to 940); 10 entries left return 8 lines after the last transfer, 28 left 20 lines after it, 234 left (a 255-entry queue) 157 lines after it; with nothing left or nothing sent, within 400 cycles. The header said the move took time after the blank, which nothing guaranteed: a game's own palette transfer placed after the call started on the last line of the blank and ran into the picture. Transfers of your own go before the call. No code change.
- chore(claude): the marker the maintainer's commit gate reads is written by the last step of `make tests` (`.claude/hooks/write-test-marker.sh`), no longer by a hook that looked for the success banner in a tool's output: displaying the hooks left a marker, and a green run in the background left none.
- perf(tools): `--lz` (`opensnes-tileset convert`, `opensnes-sprite sheet`) writes the shortest stream of the format: the split between literals and references is a shortest path over the longest match of every position in the 4 096-byte window, in place of the longest match taken at each position in turn (asked by a user of the SDK). Same tag $10 stream, same decoders, still no reference of distance 1; no stream gets longer. Measured: 1.6 % smaller on the 168 tile and map files of the examples (624 692 to 614 880 bytes), 17 856 to 17 516 bytes for the tiles of `memory/lzss_ram`, 18 816 to 18 552 for the compressed copy in `backgrounds/mode1`. Decoding time on luna moves with the split, both ways and by little: `lzssDecodeRam` about 2 % faster on the `lzss_ram` tiles, `lzssDecodeVram` 0.6 % faster on them and 0.7 % slower on the `mode1` ones. A `.pic` built with `--lz` changes bytes at the next build. Check: `convert --lz` in opensnes-tileset's golden tests (red on the previous compressor).
- chore(claude): the maintainer's working notes (`.claude/notes/`) are no longer part of this repository: they live in a private one. `.claude/rules/`, the agents and the skills stay. Comments and pages that cited a note now say what the reader needs, or cite nothing; `lint-docs` refuses a tracked note and a citation of one (anchor 23). No history was rewritten.
- perf(lib): `dmaTransfer()` is written in assembly (`dma.asm`): 1 594 master cycles a call instead of 5 696, measured on luna for 16 bytes from ROM to the WRAM port, the call and its five arguments included (libbench row `dmasmall`, new: eight such calls a repetition; PVSnesLib has no generic DMA call, the row has no figure beside it). The C version computed each register address from the channel at run time and shifted the far pointer as a 32-bit value; its code went from 412 bytes to 73. Same behaviour: a channel above 7 does nothing, size 0 is 65 536, the source bank comes from the far pointer, no screen check. Its own section, as before: a ROM that does not call it does not link it (the 66 example ROMs are byte-identical). The `dma.h` comment gives the cost and what to do when calls are many and tiny. Fixture `libtests`: channel 7, a ROM source outside bank `$00`, 300 bytes to the WRAM port, a fixed-source transfer on channel 3, channel 8 refused, and the channels' own registers read back (red with the channel offset computed as eight times the channel instead of sixteen).
- perf(lib): the audio command send path is written in assembly (`audio_vset.asm`, section `.text.audio_cmd`): 1 238 master cycles a command posted after an acknowledged one instead of 1 969 (the wait and the send, measured on luna over 32 `audioSetVolume()` calls of the new fixture `stress/audio_timeout`; the call with its argument push, 2 264 instead of 2 983). The same ports in the same order, the same sequence bits, the same port lock taken around the wait and the writes, the same refusal (`AUDIO_ERR_TIMEOUT`, WDM `$01`, `audio_error_count`, `audio_error_last`). `audioSetVoiceVolumePitch()` now calls the same wait and command write instead of its own copy: its timeout was 20 000 polls of a loop three times faster than the C one, 5 frames where every other command waited 15; both wait 15 frames now (60 000 polls of 90 master cycles, the 5.4 million of the C loop's 20 000 polls of 270). Every ROM that sends a command is 88 bytes smaller (139 with `audioSetVoiceVolumePitch()`); no routine of the shared section is dead code in a ROM that never calls it. Fixture `stress/audio_timeout`: a command never acknowledged is refused after at least 15 frames with one refusal counted, the lock is held throughout, and an `audioQueueDrain()` run from an `nmiSetLag()` callback meanwhile sends nothing (red without the lock: 15 unlocked runs and one order sent over the wait; red with the 20 000-poll loop: 5 frames).
- perf(compiler): a value tested by a mask stays in A, and what A and the flags hold is known in more places (qbe `a42bcf8`, lot A). Four rules, each behind its own switch: a mask test that only chooses a branch, `if (v & 1)`, is `bit.w #1` and leaves `v` in A for both ways out instead of reloading it (`QBE_NO_AND_BIT=1`; not for a 32-bit test, a mask whose result is used again, a value read by the test alone); the A-flow rule keeps what A holds across the `sep` / `rep` of a byte store (`QBE_NO_XFLOW_WIDTH=1`) and now reads a function holding the 0 / 1 of a materialised compare, which it left alone (`QBE_NO_XFLOW_PLUS=1`); the flags of a removable load are followed through `jmp`, anonymous labels, `bit #k` and a branch that reads no N (`QBE_NO_NZ_FOLLOW=1`). Measured on a display-sort bench handed over by a port (100 entity slots, 17 active, rank placement, insertion sort, clip): -8.77 % of master cycles a step with the small fields in `FAR u8`, -8.02 % with every field in `FAR u16`. The 66 example ROMs: 1 162 bytes of code fewer, none larger, the same pictures at the same frames. `QBE_LOTA_COUNT=1` lists the candidates without rewriting; `QBE_LOTA_FAULT=i|ii|iii|iv` are the provoked faults. Compiler checks `lota_and_bit` and its four `_off` twins; `difftest` and `difftest_stmt` pin the shapes.

### Fixed
- fix(lib): `apustream` in PAL no longer carries nothing for hundreds of frames in a row. A 50 Hz receiver tick against a 50.007 Hz picture drifts about a third of a line a frame on luna; while the tick's work covered the 2-line header at the top of the picture, the receiver stayed disarmed for the whole picture, frame after frame (up to 300 in a row with a tick work of 700). `apuStreamUpdate()` now sees a picture that received nothing (the commit resumes where the one before did, from a table that held that entry) and sets a head hold: the header of the slot the next commit starts on is held 8, 32, then 127 lines (a non-repeat count byte goes to `$80`, 128 lines, by anomie-regs and the snesdev wiki; 127 keeps off that edge), back to the last hold that received after a dead picture, and down again by halving the gap to the last hold seen dead, then 8 lines every 16 alive commits; the receiver, unchanged, re-arms on the held header once its tick is done. A verdict lags two commits behind the hold it judges, so each step up is decided before the verdict on the one before; escalating from the hold that failed instead (never overshooting) measured worse: runs of up to 6 empty frames, PAL means 48.1 and 68.4 frames against 47.1 and 65.6. Manifest `audio_apu_stream_pal` asserts that the hold is taken (`as_held`, 21 commits; the example now takes 117 frames in PAL), `audio_apu_stream` that it stays off in NTSC; `apustreambench hold` (in `make bench-apustream`) fails if two bad PAL phases take no hold or leave more than 6 empty frames in a row. `apuStreamVblank()` only writes that count byte in the slot it commits (never over an empty table's terminator), and the reach counts the committed hold, so a sequence number HDMA may have shown is still never given to another entry. Off in NTSC, where the tick moves about 52 lines a frame and a hold only cost rows (measured on eight phases, frames to the end of the stream: NTSC tick work 286, 77 mean with the hold off, 122 with it on; 700, 129 and 180). Measured on luna (`devtools/apustreambench`, `--perframe 400`, eight tick phases), frames to the end of the 23 KB stream: PAL tick work 286, mean 67.0 -> 47.1, longest run of empty frames 117 -> 4; tick work 700, 182.2 -> 66.8, 300 -> 4 (with up to 127 lines held, the frames of that stretch carry less: the bound of full frames, about 48, is not reached); NTSC 77.0 -> 77.4 and 129.5 -> 129.1. Sweep 30/30, guard 8/8, phase 12/12 with APU RAM equal to the stream, stop 12/12; phase grid PAL 700 at PH 900 and 1500: 149 and 92 -> 258 and 348 bytes a frame; PAL 1/5 late frames with tick work 400 and 700: 371 -> 365 and 359. The vblank part costs 42 dots more (1 091 against 1 049, the measure's 382 taken off), 144 more in a PAL frame that writes a hold (1 193, three lines and a half), still ending by line 236. A reach that counted the hold while the vblank part never wrote it stops the stream in PAL (APU RAM wrong, thousands of bad acknowledges, manifest `audio_apu_stream_pal` red); a reach that ignores the hold errs on the safe side and no bench sees it. Measured on luna only.
- fix(compiler): the link reads a link file line of up to 3 071 characters whole, and refuses a longer one (wla-dx fork `08c7bcf`, 10 patches). `wlalink` read the link file 254 characters at a time and took the rest of a longer line for the next line, in silence: a project in a deep directory, whose link file lists the library's objects by absolute path, failed with `LOAD_FILE_DATA: Could not read all … bytes of "…/dir/"` (the object's name cut away), and the rest of a cut line could have named another object of the current directory or changed a `[definitions]` value. A longer line now stops the link with `linkfile:N: LOAD_FILES: line longer than 3071 characters.`, a name longer than 2 047 characters with `a name longer than 2047 characters`. No ROM byte changes (67 of 67 examples identical). Fixture `testing/fixtures/compiler/link_long_line`.
- fix(compiler): a byte store whose value is the low byte of an address, right after another byte store (`REG_A = 4; REG_B = (u8)(u16)table;`), no longer runs part of its operand as an instruction. A byte store leaves the accumulator at 8 bits for the next one, and the second store loaded the address as `lda.w #table` there: the CPU took two bytes for the `lda`, then ran the address's high byte as an opcode (`$00` a BRK, `$80` a jump). Every `(u8)` of an object's, a static's, a function's or a FAR object's address, with or without an offset, took that path after a byte store, since February 2026 (the byte stores that share one 8-bit section). It is now `lda.b #<(table)`, the byte the store keeps; a single byte store, a high or bank byte and a value in a variable were never affected. No example of the corpus had the shape: every example ROM is byte-identical. The compiler now checks every function it emits and stops with an internal error on an immediate encoded at a width the CPU does not run it at, or a block label reached in 8-bit mode, rather than write such a ROM; `devtools/check_accu_width.py` reads every generated `.c.asm` of the tree in `make tests`. Pinned by the compiler check `byte_imm` and the fixture `testing/fixtures/compiler/byte_imm` (on luna: red before, the first function stopping at the BRK).
- fix(runtime): crt0's `InitHardware` writes COLDATA (`$2132`) `$E0`, the three planes with intensity 0, so the fixed colour starts black; it wrote 0, which selects no plane and leaves the fixed colour at its power-on value, which fullsnes gives as unknown and unchanged by reset. A ROM that turned colour math on against the fixed colour before setting it (`colorMathInit()` already writes `$E0`) could start with any tint on a console. luna powers the fixed colour to 0, so no picture changes in the corpus. `ppuReset()` writes the same value as it did, now the same as crt0's. Guard: the manifest `testing/manifests/boot_coldata.toml` boots `text/print_string` from random PPU registers (luna v1.45.0) and reads the fixed colour as black; with the write patched to `$00` it fails.
- fix(lib): `apuExecute()` no longer reports a started program as not started when an interrupt falls in its wait (reported by a user of the SDK). It waited for the IPL's echo of its command on port 0, and the echo lives only until the program writes its own port 0: one whose first instruction is `mov $F4,#$00` clears it 22 SPC700 cycles later, some 460 master cycles, about seven polls of 66 to 82. An NMI or an IRQ that held the loop longer across the echo left it reading the program's value, and the call returned 1 after its 65 536 polls, 13 to 16 frames, with the program running. It now takes any value of port 0 other than the one it showed before the command (the IPL changes its port 0 at that echo only, and the program's first write is as good a proof): two more instructions (`sec`, `sbc #$22`, 4 CPU cycles a call), same bound, same returns. The new fixture `stress/apu_exec` sweeps the call across the NMI of line 225, whose `nmiSetLag()` callback holds the CPU some 2 500 master cycles, against such a program, 80 rounds: 0 rounds return 1, 11 or 12 had the NMI inside the wait (the interrupted PC, read by the callback); on the library before, 10 to 12 rounds returned 1 in each build, every one with the NMI inside the wait (`values.r_fail: 0xB violates eq 0x0`), and the old exact compare put back turns it red again. Passes built LoROM, FastROM, HiROM, HiROM FastROM and SA-1. A program that does not write its port 0 at once sees no change. One case stays: a program whose first write to its port 0 is the value the port showed before the call (after `apuUpload()`, the last index sent, (size - 1) & $FF) still reads as not started when an interrupt hides the echo; `apu.h` says so.
- fix(lib): the `apu` module links in a HiROM ROM. `apu.asm` included the LoROM memory map in every flavour of the library, and the link of a HiROM ROM that listed `apu` (or `audio`, which depends on it) stopped on "ROMBANKMAPs don't match"; it includes the map of the flavour, as the other assembly modules. `stress/apu_reset` and `stress/apu_send3` pass built HiROM and HiROM FastROM.
- fix(build): the clang syntax check of a C source receives the project's `CFLAGS` (reported by a user of the SDK). It passed only its own flags, so a project configured by `-D` could fail its check on its own `#error` while cc65816 compiled it, and a branch of an `#if` behind a `-D` was never checked. It now reads what the compiler reads (`-I`, `-D`, all cc65816 accepts). A branch checked for the first time may stop a build that passed: a warning that was there all along, or a build whose `-D` leaves a function or a variable unused (a test build that cuts a call out, a fault injected by `-D`). The project then keeps that name used under the same `-D` or compiles it out with it, adds `CLANG_LINT_FLAGS += -Wno-error=unused-function` (or `-Wno-error=unused-variable`) after the include of `common.mk`, or builds that variant with `SKIP_LINT=1`. Check: `make test-project` (red with the previous rule).
- fix(lib): `vramQueueFlushUntil()` charges the time it really takes. It counted 64 bytes (512 master cycles) from its counter read to its first transfer, and nothing for its halving search; measured on luna, the path takes 1 430 master cycles without a search and about 540 more a halving pass (five passes, 2 694). Called late in the blank with small entries, it wrote into active display (326 bytes over the new fixture `stress/vram_lag` with the old charge, 92 without the search's). `VRAM_QUEUE_UNTIL_COST` is 184, and the search's passes are charged before it runs (64 bytes a pass, 24 once). It sends a little less a VBlank: 21 entries of 128 bytes instead of 24 with 48 queued and line 262 (neither writes outside the blank there, `luna strict`; the old charge relied on the margin of that case).
- fix(lib): the dynamic sprite engine's NMI hook takes overscan into account. Its VBlank budget is set for a 224-line frame, and with `videoSetOverscan(1)` the blank starts at line 240, 15 lines later: the default budget then ran the hook past the blank, and the OAM DMA and the VRAM queue flushed after it with it (fixture `stress/dyn_budget`, two passes under overscan with every sprite changing frame every frame: 48 128 VRAM and 102 272 OAM bytes written outside the blank on NTSC, 17 664 and 75 072 on PAL, measured on luna, which starts the NMI at line 240 and leaves lines 225-239 out of the blank under overscan). While overscan is on, the hook now sends within the budget less `OAM_DYNAMIC_BUDGET_OVERSCAN` (2 475 bytes, 15 lines of 165), never less than one 32x32 frame: 1 165 bytes from the NTSC default, one 32x32 frame a VBlank, 9 415 from the PAL one. It reads `setini_shadow` at each VBlank, so `videoSetOverscan()` may come before or after `oamDynamicInit()`; `oam_dynamic_budget` is not changed. Measured with the fixture's 544-byte OAM DMA and its row and column flushed after `WaitForVBlank()`: nothing outside the blank; two 32x32 frames a VBlank still fit under NTSC overscan and three did not (eleven and twelve on PAL), the same one-frame margin the 224-line defaults keep. Without overscan the hook costs 80 master cycles more per VBlank with something queued (SlowROM, measured), and sends the same. A queue that drains one 32x32 frame a VBlank under NTSC overscan waits longer: the fixture's overscan pass took 205 frames to drain against 97 before.
- fix(templates): `APU_CHECK_RESET` leaves the S-DSP at `FLG = $E0` (soft reset, mute, echo writes off) before it jumps to the IPL; it wrote `$60`, without the soft reset. The IPL boot ROM never writes `FLG`, so a program that hands the APU back to it is asked to leave `$E0`, the value `FLG` holds at power-on and at reset ([snesdev wiki, S-DSP registers, FLG](https://snes.nesdev.org/wiki/S-DSP_registers); fullsnes, FLG): the next program meets the DSP as a cold boot leaves it. The soft reset does not stop the echo (same page; anomie's S-DSP doc), so the release wait and the echo fade stay as they were, and the macro stays 70 bytes. **A program run after `apuReset()`** must write `FLG` with bits 7 and 6 clear (and `KOFF` 0) before its first `KON`, as from a cold boot: the DSP polls bit 7 every sample and a `KON` written under it is lost (fullsnes, KON/KOFF notes). The lib's audio driver, the SNESMOD driver and the SPC700 programs of `apu_switch`, `speech_synth` and the `apu_reset` fixture all write `FLG` first. `testing/audio_faults.py` now also reads every `FLG` write of the `apu_reset` fixture (`luna state --dsp-trace`) and expects `20 00 E0 20 00 E0`; the old macro gives `20 00 60 20 00 60`.
- fix(templates): `APU_CHECK_RESET` (`templates/memmap_spc700.inc`) no longer clicks. It wrote `KOFF = $FF` and muted the DSP (`FLG = $60`) 10 SPC700 cycles later, so every voice and the echo were cut at full level: `luna audio-check` found the cut at the swap of `examples/audio/apu_switch` (a gap at frame 150) and, on the new fixture, a click at each of two swaps. The macro now keys every voice off and runs a loop of 256 turns (12.5 to 17.5 ms) in which the release runs out (the envelope falls by 8 a sample from at most 2047: 256 samples, plus up to 2 before `KOFF` is polled) and both echo volumes step to 0 (the echo buffer is still heard after its writes stop), then mutes, acks and jumps to the IPL. Measured with `--dsp-trace` on `apu_switch`: `KOFF` and the mute 10 SPC700 cycles apart before, 13 210 after. A release without the echo fade still clicks on the fixture (`gap 2 click 1`: the echo tail cut by the mute). The macro also reads `$F4` a second time before it acts: a port read while the S-CPU writes it can return a wrong value, and a false `$FE` would throw the program away. **A program of your own that uses the macro:** it is 70 bytes inline (30 before); a wait loop that branches back over it keeps 56 bytes of its own code at most, past which the link refuses the branch ("Too large distance"). Fixture `testing/fixtures/stress/apu_reset`, judged by the new `testing/audio_faults.py` (`luna audio-check`, in `make tests`): `gap 1 click 2` on the old macro, 0 faults now.
- fix(lib): `apuReset()`, `apuUpload()` and `apuExecute()` no longer wait for ever: each returns `u8`, 0 on success, 1 when the SPC700 does not answer (like `apuWaitBoot()`); a caller that ignores the result compiles as before. `apuReset()` on a program that never polls for the request, or on a dead SPC700, froze the game; it now gives up after 8 x 65 536 polls (at least 1.61 s, from FastROM; measured 101 frames from FastROM, 125 from SlowROM), five times the longest legitimate wait (0.33 s: the `audio` driver busy in an echo configuration, then the macro's fade and the IPL start-up), and writes 0 to port 0 so that a program that polls later does not reset itself. `apuUpload()` and `apuExecute()` give up after 65 536 polls per handshake (at least 0.2 s; the IPL answers in microseconds); the IPL session is then lost, and the ports hold what was last written. The bound costs `apuUpload()` 4 CPU cycles a byte: the 13.6 KB image of `audio/speech_synth` takes 10 ms more (its sound starts 321 samples later, `luna diff --audio --align-onset`). `audioInit()` returns `AUDIO_ERR_TIMEOUT` when the upload or the start of its driver times out. The `apuWaitBoot()` comment said its bound was seven frames: 15 measured. Fixture `testing/fixtures/stress/apu_reset` (`apu_reset.toml`): on the old library the ROM hangs in its fourth step (`r_done` never written).
- fix(lib): the `audio` driver takes a command byte only when two successive reads of `$F4` agree. A port read while the S-CPU writes it can return a wrong value (snesdev wiki, Errata, S-SMP; fullsnes and anomie give the S-CPU side of it as the OR of the old and new values), and the command read was the one place where the value seen was the value used: if the SPC700 side ORs too (fullsnes: "the details are unknown"), `$44` (VVOL) OR `$83` (KOFF) is `$C7`, a VGAIN nobody sent. 5 SPC700 cycles once per command; the idle loop does not pay them. The waits of a sample load need no second read (each waits for the one value the CPU writes next on `$F4`, after its data), nor do the 65816 side's waits, which compare with the value they expect. luna does not model the hazard: this change is not reproduced, only reasoned. The SNESMOD driver already reads its command port twice and re-reads after each change it detects; it is unchanged.
- fix(lib): `oamDynamic8Draw`, `oamDynamic16Draw` and `oamDynamic32Draw` called directly (no metasprite) own the OAM N bit: set for a small half, cleared for a large one, whatever the caller put in `oamattribute`. Until now the attribute was copied as given, so a small direct draw without `OBJ_NAMETABLE_HIGH` read its tiles from the first name table. Fixture `stress/dyn_sizes` d3s, d5s, d3l (red on the old library).
- fix(lib): the dynamic sprite engine draws the small half of `OBJ_SIZE16_L64` (16x16) and of `OBJ_SIZE32_L64` (32x32) small: size bit 0, tiles from the second name table, uploaded at `vramSmall`, slots counted on the small counter. Both were drawn as large sprites (size bit 1, uploaded at `vramLarge`): under `OBJ_SIZE16_L64` the 16x16 took the large pool unless the pair was `OBJ_SIZE16_L32`, and `oamDynamic32Draw` always used the large pool. The small dynamic tiles now live in the second name table in every pair (8x8 in modes 0-2, 16x16 in 3 and 4, 32x32 in 5). Pairs 0 to 3 run the same path as before. Fixture `stress/dyn_sizes` (red on the old library: the size bits and both upload addresses of the two cases, 6 asserts).
- fix(lib): the dynamic sprite engine's NMI hook sends only what fits a VBlank budget, oldest frame first, and keeps the rest queued in order for the next VBlank. It sent up to seven queued frames whatever time was left, before the OAM DMA (seven 32x32 frames ran past the blank: the OAM DMA and the VRAM queue flushed after it were lost, 31 574 VRAM and 76 160 OAM bytes over 1 024 frames of `make bench-slots`, NTSC, `dyn16`), the last of its batch first, and moved what was left to the front of the queue inside the blank. The budget is in bytes (`OAM_DYNAMIC_COST_32` / `_16` / `_8`: 910, 331, 168, the tile bytes plus the hook's own time, measured on luna), less what the end of frame spends hiding sprites; `oamDynamicInit()` sets `OAM_DYNAMIC_BUDGET_NTSC` (3 640, four 32x32 frames) or `OAM_DYNAMIC_BUDGET_PAL` from STAT78, and `oamDynamicSetVBlankBudget()` changes it. A frame that waits leaves its sprite on its previous frame's tiles, whole. The queue is a ring: nothing is moved in the blank. A byte budget and not a scanline check: reading the V counter would overwrite the latch the Super Scope read uses. Fixture `stress/dyn_budget` (NTSC and PAL).
- fix(lib): every dynamic sprite draw is bounded: a 32x32 sprite past the sixteen slots of its tables, a 16x16 past 64, an 8x8 past 128, or any draw past the 128th OAM entry of the frame is not drawn (no OAM entry, nothing queued, its refresh flag kept) and is counted in `oam_dynamic_refused`. A seventeenth 32x32 sprite read past `lkup32idT` / `lkup32idB` (wrong tiles, an upload to wherever the next word pointed), a 129th draw wrote into the OAM's high table. `OAM_DYNAMIC_SLOTS_32` / `_16` / `_8` name the counts.
- fix(tools): an indexed PNG whose palette holds the same colour twice keeps every pixel's own index (`opensnes-sprite`, `opensnes-tileset`, `opensnes-tilering`). On a 1, 2 or 4-bit PNG the decoder looked each pixel's colour up again and merged the two entries into the last one, exit status 0 and no message: with black at 0 (transparent) and at 8, every transparent pixel came out as 8, opaque. 8-bit PNGs were not affected. Under `--palette` (`opensnes-sprite`, `opensnes-tileset`), where the imposed palette holds a colour twice, a pixel whose own index already has its colour keeps that index, at any depth and from a BMP too (it took the first match). A pixel whose index is past the PNG's palette is refused at every depth, with its position (an 8-bit one was read as black). **A 1, 2 or 4-bit PNG with a colour repeated in its palette converts differently now: to the indices it holds.** Goldens in `opensnes-sprite` and `opensnes-tilering`.
- fix(tools): `opensnes-text` reads a 1, 2 or 4-bit indexed PNG whose width does not end on a byte without reading past the decoded picture (the decoder packs the rows without padding): such a sheet is refused for its size, as before, no longer after an out-of-bounds read.
- fix(lib): `mapLoad()` loads tile-definition and tile-property tables held in RAM. It copied both into the engine's buffers by DMA to the WRAM port (`$2180`), and the console cannot DMA from WRAM to that port: with a table in plain C RAM, in `FAR` RAM or in bank `$7F`, nothing was written, and the engine kept zeros or the previous map's tables (`luna strict`: R6 faults; `mapGetMetaTilesProp()` returned 0 everywhere). A table in WRAM is now copied by the CPU (`mvn`), a table in ROM or SRAM keeps the DMA; each table is decided alone. A source in plain C RAM (bank `$00-$3F` / `$80-$BF` below `$2000`) is read through bank `$7E`, the same bytes, so the fixed-size copy past the end of a short array stays in RAM instead of reaching the I/O registers at `$2100`; a map in plain C RAM is kept the same way, for the engine's reads past its last row. Cost of a table from RAM, measured on luna: 53.6 master clocks a byte against the DMA's 8, both tables 280 000 master clocks more (0.78 of an NTSC frame), at load time with the screen off. A map in RAM already worked (the CPU reads it). No API or file-format change; ROMs whose tables are in ROM run the same code path as before. Fixture `libtests`: three loads (tables in plain RAM; map in plain RAM; map and tile table in `FAR` RAM with the property table in bank `$7F`, then the streaming walk), red on the old library (2 vectors and the 957-word VRAM window, 955 words wrong).
- fix(lib): `objLoadObjects()` loads an object table held in RAM, and the `tilering` staging copy brings characters held in RAM. Both copied the caller's data into WRAM by DMA to the WRAM port (`$2180`), which the console cannot do from WRAM: nothing was written. With a table in plain C RAM, in `FAR` RAM or in bank `$7F`, `objLoadObjects()` replayed the previous table from its buffer (the init callbacks received its positions and ranges), or, before any load, found zeros, called nothing and walked past its buffer to the first `$FFFF` word; with `char_parts` pointing into RAM (a game that unpacks its characters), the staging buffer kept the previous frame's bytes and the VRAM slots got wrong characters (`luna strict`: R6 faults). A source in WRAM is now copied by the CPU (`mvn`); ROM and SRAM keep the DMA. As in `mapLoad()`, a source in plain C RAM is read through bank `$7E`, so the object table's fixed 802-byte read past the end of a short table stays in RAM instead of reaching the I/O registers at `$2100`. The staging contract is kept: the frame's characters land in the staging buffer in order (a frame may mix parts in ROM and in RAM; the WRAM port is moved past each CPU copy) and leave in one queue entry per run of slots. Direct mode (DMA from the characters to VRAM) was not affected. Costs measured on luna: an object table from RAM 43 100 master clocks against about 6 400 by DMA, once per load; a character from RAM about 1 700 master clocks (53.6 a byte) plus about 2 400 a run, against about 256 by DMA; characters in ROM pay a bank test per run, 228 master clocks on average (`scrolling/tile_ring`, one lap: 209 000 master clocks over 1 150 frames, 0.05 % of the frame time). `dmaTransfer()` documents that its source must not be in WRAM when the destination is the WRAM port. No API change. Fixture `libtests_wram_dma` (manifest `libtest_wram_dma.toml`): four object tables (ROM, plain RAM, `FAR`, `$7F`) and four character parts in the same places, mixed with a ROM part within each frame, read back from VRAM; red on the old library (12 of 15 argument words wrong for each RAM table, 350 or 351 of 512 VRAM bytes wrong for each RAM part; 3 174 R6 faults).
- fix(tools): an asset whose file name starts with a digit (`1up.png`) can be used from C. The asset tools name its symbols `asset_1up_*` (they were `_1up_*`, which the compiler refuses: the assembler keeps a label that starts with `_` inside its section, so no C could ever reach them), the metasprite table of `opensnes-sprite sheet` and the clips of `opensnes-sprite anim` take the same name (the table was `1up_metasprite0`, not a C identifier), and a name starting with `-` or `_` is prefixed the same way. A metasprite table of a file with `-` in its name (`my-hero.png`) was not C either: it is `my_hero_metasprites` now. The output files keep the asset's name. Fixture `testing/fixtures/compiler/digit_asset`.
- fix(build): `assets_gen.asm` builds when the last settings file in sorted order writes no `_data.as` (an Aseprite export whose name differs from its sheet's, say). `make` stopped with `Error 1` on `assets_gen.asm` and no message.
- fix(compiler): a C source whose name starts with a digit (`1unit.c`, `8bit.c`, `0FFh.c`, `9.c`) builds. The labels of a unit's string literals, compound literals, block-scope statics and `__func__` start with its file stem (`1unit_string.1`), which WLA-DX reads as a number: the unit compiled, then failed to assemble as soon as it held one of them (`Couldn't parse ".dl".`; for `0FFh.c`, `Invalid use of modulo`). The driver (`cc65816`) now writes the prefix `tu_<stem>` for a stem that starts with a digit: `tu_1unit_string.1`, and a file-scope `static` is `name.tu_1unit`. Every other source name gives the same output as before (the 66 example ROMs are byte-identical); a name that starts with `_` is still refused. **A project that names such a static from assembly or a Makefile setting** (`SFRAME_EXCLUDE := name.1unit`) writes `name.tu_1unit`. Fixture `testing/fixtures/compiler/digit_stem` (eight digit-named units linked and read back on luna), driver check in `devtools/compiler-tests/run.py`.
- fix(compiler): under `wlalink -d` (the default link), a `.DEFINE` written inside a section keeps the label it names (wla-dx fork `b9a3589`, 9 patches). A definition is not part of its section's bytes, but the discard counted the labels a calculation names only when the calculation's own section was kept: `.DEFINE X target+1 EXPORT` written in a section nothing names, and used by live code of another object, lost `target`'s section too, and the live word was written as `$0001` (the label's unplaced address), with no message; the same holds for a plain alias, a chain of definitions and a target in a third object. A definition now keeps what it names wherever it is written, as one at file scope always did. The link now fails, naming the file, the line, the label and its section, rather than write a value read from a label whose section was discarded (no known input reaches that net any more); and a calculation in a `BANKHEADER` section no longer crashes `-d`. The 66 example ROMs are byte-identical. **A project whose `.DEFINE`s inside sections name labels in otherwise unreferenced sections**: those sections now stay in the ROM, as they did without `-d`. Fixture `testing/fixtures/compiler/discard_define`.
- fix(compiler): the link no longer takes an unknown `prefix.label` for `label` when `prefix` is not a namespace (wla-dx fork `f8ce89f`, 8 patches). `wlalink` retried any dotted name it could not find without its first part, so `.dw typo.bar` linked to `bar` without a word. It now does so only when `prefix` is a namespace the link knows (a section of that namespace, or a label named `prefix.something`); otherwise the link fails on the unknown label, as before, and a second line says why when `label` exists: `"typo" is not a namespace of this link (…), so "typo.bar" is not read as "bar"`. Under `wlalink -d` (the default link) a label reached only through such a namespace fallback lost its section, and the reference was written as `$0000`, silently: the discard now resolves names the way the link does. The SDK, its examples and its library use no namespace: the 66 example ROMs are byte-identical. **A project that includes a file `NAMESPACE "ns" ISOLATED`** and names global labels from it: the fallback still works when the included file defines at least one label of its own; when it defines none, the link fails naming the label: name it as it is, or define a label in that file. Fixture `testing/fixtures/compiler/link_namespace`.
- fix(compiler): a function, file-scope object or `extern` whose name starts with `_` is refused when it is used, with the source file and the identifier (qbe `53cc055`). WLA-DX keeps a label that starts with `_` inside the section that defines it, and every C function and object has a section of its own: nothing else can reach it. A `static const u8 _t[]` of `main.c` compiled and linked, and `r = _t[i + 2]` read the bytes of the function `main` (wlalink retries the unknown `_t.main` without its first dotted part, as `main`); the table was left out of the ROM. Other such names failed the link, and an `extern` named `_sizeof_x` linked to the size of a label `x`. The message: `static object _t starts with _, and the assembler keeps a label that starts with _ inside its own section …; rename it`. A source file whose name starts with `_` is refused the same way when one of its string literals, block-scope statics or compound literals is used (their labels are `<stem>_<name>.N`): rename the file. Not refused: members, parameters, locals, block-scope statics, `goto` labels, typedefs, enum constants, and a definition nothing in its file names (the library's `__opensnes_force_emit_*` anchors). The 66 examples and the library are byte-identical. Refusals `negative/underscore_*` (a static const table, a global, a `__far` object, a static and a global function, an `extern` read, an `extern` address held by an object, `_sizeof_`) and `negative/_stem`; check `underscore_names` for the names that keep compiling. `QBE_LABEL_FAULT=noguard` skips the guard.
- fix(compiler): the link drops an asset nothing refers to (wla-dx fork `f6f3ba7`, 7 patches). `wlalink -d`, the default link, never dropped a `SEMISUPERFREE` section: its list of discardable statuses missed that one (upstream has the same line), and `ASSET_SECTION`, the asset tools' blobs, every C `const` object (`.rodata.N`) and the library's `.mul32`, `.div32` and const tables are all `SEMISUPERFREE`, so each stayed in every ROM, used or not. On the 66 examples, 1 145 to 29 746 bytes leave each ROM (`.mul32` and `.div32`, 1 208 bytes with the helper only they call, where no 32-bit multiply or divide is compiled; the `DECLARE_*_ASSET` structs a program does not use and the blobs only they named; unused library tables); the pictures are the same at the same frames. Run 600 frames on luna, the ROMs built before the change never read or executed a byte of a dropped section, by CPU or by VRAM DMA, but the masked high byte of a 16-bit byte read at the end of a neighbour. The link names the dropped sections whose name starts with `asset.` (`ASSET_SECTION`, `GSU_SECTION`, the asset tools): `[LD] assets nothing refers to, left out of the ROM: town_map (2048 bytes), …` (`wlalink -v1`, whose discard line now gives the size). A dropped C `const` object and a hand-written section of any other name get no line. **A project that carries its own `SEMISUPERFREE` sections**: each one that nothing names now leaves the ROM, silently; one that your code reads only through a computed address (the bank after a label's, an offset past another section's end) must be declared `KEEP` on its `.SECTION` line, or `ASSET_SECTION_KEEP "name"` (`templates/assets.inc`); `LD_DISCARD=0` links everything. A reference through `_sizeof_label` or the bank byte `:label` keeps the label's section (the first made the link fail on an unknown `_sizeof_` label until the discard counted it). Fixture `testing/fixtures/compiler/discard_assets`: an unreferenced asset and C const are gone, a referenced one, one named only by `_sizeof_`, one only by its bank byte and an `ASSET_SECTION_KEEP` one are in the ROM.
- fix(tools): on a LoROM image past 64 banks, the post-link check (`opensnes-rom check`), `symmap.py` and `check_bank_reads.py` no longer take linker bank 64 and up for banks `$00` and up. A FastROM build prints linker bank 64 as `c0:` in the `.sym`, and the fold of the `$C0` HiROM window brought it back to bank `$00`: assets reported in bank `$00`, its free space read from another bank's labels, and a bank-blind C read of data in those banks passed. The mapping is now read from the `.sym`; on a LoROM image, linker banks `$7E` and `$7F` keep their CPU bytes `$FE` and `$FF`, apart from WRAM.
- fix(build): the C lint no longer stops a build under clang 23 on `-Wunused-but-set-global`, a warning that release added (a `static` variable written and never read). It is printed as a warning; the other warnings still fail the build, and older clang releases are unaffected.
- fix(compiler): a 32-bit mask of a 32-bit 0 / 1 chosen by a one-bit test, `((a & 1) ? 1UL : 0UL) & 63`, compiles (qbe `9c97bbc`); qbe stopped on an assertion of its value numbering (`assoccon`). The optimizer replaces the 32-bit choice by the 16-bit test that makes it, an operand this target reads zero-extended, and the step that merges the constants of two `&` in a row asserted that both were 32-bit. It now leaves such a pair as it is: merging across the widening would be wrong for `+`, `-` and `*`. The corpus and the library are byte-identical; the fixture `testing/fixtures/compiler/assoc_widen` checks the values (high half included) and `difftest_stmt` pins the shape as `p17` (found by `--batch idiom`, seed 62339485).

## [0.56.0] — 2026-11-21

### Fixed
- fix(tools): `opensnes-rom check` no longer takes a table of WRAM bank `$7E` or `$7F` at `$8000` or above for bank-blind ROM data: the 16-bit address of such a table (`pea.w tab`, an offset handed to a WRAM-port copy) is a plain offset of RAM, read by `lda.l tab,x` through its own bank. The check still refuses a table of ROM bank `$01` or above read with a 16-bit address. A golden case pins the first.
- fix(tools): `opensnes-tileset convert` names `--flip` (not the nonexistent `-F`) when a map needs more than 1 024 tiles, and no longer advises it when it was already given: the message then says the mirrored tiles are already merged and to reduce the image. Two golden cases pin both messages.
- fix(compiler): a 16-bit value used once as the second operand of a 32-bit `+`, `&`, `|` or `^` keeps its stack slot (qbe `c3b1f3f`). The rule that drops the store of a commutative operation's second operand counted on the 16-bit path's swap, which loads it from the accumulator; the 32-bit path reads it from its slot, and the compiler stopped on an internal error ("has no stack slot"). Found by the differential hunt (seed 9922: two helpers copied into a loop, the second returning a compare, xored into a `u32`; reachable with `static inline` helpers). Loud, never a wrong value; pinned in `testing/difftest_stmt.py`.
- fix(compiler): `__attribute__((noinline))` and `[[gnu::noinline]]` keep the function a function (cproc and qbe, I1 S3). cproc skipped the attribute like any hint it did not know, so a `static` function with one call site marked `noinline` was absorbed into its caller all the same. It now reaches QBE as the `noinline` linkage keyword, and every inliner refuses the function: the one-site rule, the small inliner of `inline` and the copy of `static inline` at several sites (GCC's meaning). On a declaration it holds for the definition; on an object, or on a parameter, it is ignored, as GCC does. No source of the library or of the examples writes it: every `.c.asm` and ROM is byte-identical. The compiler checks and fixtures that need a static function to stay a function mark it `noinline` instead of relying on a second call site (check `noinline`; `QBE_INLINE_FAULT=noinline` is the provoked fault). `devtools/gapbench` has two rows more, `callst` and `chainst`: `call` and `chain` with `static` callees of two call sites each, not in the means.
- fix(compiler): no label the compiler writes ends in `.b`, `.w` or `.l`, which the assembler reads as an operand size (qbe `f2e1f03`). The inliner names a copied block `inl<n>_<callee>.<index>.<block>` with the block part cut at 40 characters; three levels of copies could end the cut right after such a suffix, and the link failed (`Reference to an unknown label`). Such a cut now gets a trailing `_`; every other label is unchanged (the 65 examples and the library byte-identical). The back end also refuses any function, block or object label of that shape: a block label is an internal compiler error, and a file-scope `static` of a source named `b.c`, `w.c` or `l.c` (named `g.b`) is refused with a message saying to rename the file. Until now that source failed to link, or, when another file defined a global of the shorter name, linked and called it: `jsl g.b` called `g`. Fixture `testing/fixtures/compiler/inline_label_cut` (three levels of copies cut on each suffix, values against a host model, main loop and NMI; `QBE_INLINE_FAULT=label` makes the compiler refuse the label, adding `QBE_LABEL_FAULT=noguard` makes the link fail), check `inl_cut`, refusals `negative/b`, `negative/w`, `negative/l`.
- fix(tools): `opensnes-rom check` refuses a write to the WRAM port (`$2180-$2183`) in a `static` C function that an NMI callback reaches. cc65816 names a static `name.unit` and the lint read names without their dot: such a function was neither a function nor a callee, its body was taken for the end of the function above it in the file, and the write passed when that function was not reachable. Golden case `nmirace_static` (accepted before, refused now); the 65 examples pass unchanged.
- fix(compiler): the same sources link to the same ROM on every system. `wlalink` sorted equal sections with an order that was not one (`-1` both ways), and `qsort()` of macOS and MinGW placed them differently from glibc's: on all 65 examples the Linux, macOS and Windows ROMs differed (8 console-module RAM variables at other addresses). The sort is now stable (wla-dx fork `96e7860`, 6 patches). Linux ROMs are byte-identical to before; the five hash lists of the CI (`devtools/compare_rom_hashes.py`) are the check for the other systems.

### Changed
- revert(compiler): the G1 idioms I1 to I5 and their switch `OPENSNES_G1_IDIOMS` are removed (qbe `d38a30a`, five reverts, no history rewritten); the campaign stops on the owner's decision of 2026-11-21. Measured on the games' paths the idioms did not pay. Kept: the XY lot, the R2 equivalence harness, `difftest_stmt` (its second batch of loop and widening shapes, without the idiom census), the path and soa rows of the bench. The fixture `g1_idioms` is removed with the idioms.
- perf(lib): `audioPlaySampleOn()` (so `audioPlaySample()` and `audioPlaySampleEx()`) starts a note in two handshakes, not three, when its volume and its pitch both change: one VSET (`audioSetVoiceVolumePitch()`'s command, the volume split by the driver's pan weight) then the key on; a pan that changed adds one VPAN, as the VVOL did before. A note whose volume or pitch alone changes, or neither, is unchanged. Fixture `testing/fixtures/stress/audio_note` counts the commands of each case (red on the old code: 3 commands where 2 are asserted). The four audio examples that start such notes shift by 2 samples at the first onset (`luna diff --audio --align-onset`: MATCH, largest window 0.61 %), `baselines/audio.json` re-captured for them.
- perf(compiler): the byte swap of a 16-bit word, `(u16)((w << 8) | (w >> 8))` in either order, is one `xba` (qbe `8591689`); it was two `xba`, two masks and an `ora`. Exact for every value, no range fact; a signed `>> 8` and 32-bit operands are left as they were. A loop reading two big-endian words through `*(u16 FAR *)` and swapping them takes 619 master cycles an iteration instead of 957 (SlowROM; 526 instead of 810 FastROM). No example of the corpus contains the shape: their ROMs are unchanged. `QBE_NO_BSWAP=1` turns it off; fixture `testing/fixtures/compiler/bswap`.
- perf(lib): `oamPlaceWorld()` places a sprite of a large batch in 939 master cycles instead of 1 301 and hides one in 588 instead of 936; a call of one sprite takes 3 181 instead of 4 372 (SlowROM, `devtools/placebench`; FastROM 814 / 1 121, 509 / 803, 2 730 / 3 780). With `order` and `visible[]`: 1 235 / 1 590 placed, 991 / 1 241 hidden, a call of one sprite 3 368 / 5 100. Every shape and every count measured saves: 32 sprites 21 to 36 %, one sprite 21 to 39 % (size 0 the lowest), 2 to 8 sprites 8 to 17 %. `devtools/libbench` `world` 31 747 -> 23 767, `worldo` 36 309 -> 27 803. A bench row set written after one game's calls (batches of 18 and 20 sprites 32x32 with `order` and `visible[]`, a quarter on screen, and five small ones) saves 10 593 master cycles a frame on its two large calls (18.3 %, 3.0 % of a frame) and 16 450 with all seven (15.9 %). How: the batch read through the data bank, groups of eight entries unrolled with their ninth x bits written once as a word, the camera in the direct page, a straight path for one sprite and a short loop up to eight. Three differences, nothing else: the two camera arguments on the stack are no longer rewritten as camera - size; the tile and attribute bytes of a hidden sprite are left untouched (x, y and the ninth bit hide it, as `oamHide()`); up to 30 bytes of `tcc__lf` are used (the ABI gives 40). Within a call the ninth x bits of a group of eight land after the group's entries; the vblank handler never sends the table during a call. The section grows from 530 bytes to 7 751, `SUPERFREE` (linked in bank $01 when bank $00 is full: `examples/sprites/world_sprites` frame for frame identical). `testing/fixtures/stress/world_place` passes; `devtools/placebench` (new) times the function against the previous body on the same batches and refuses a row whose OAM shadow, `visible[]` and flags differ.
- perf(compiler): `tcc__lf`, the direct-page block of the temporaries no call crosses, has 20 words instead of 16 (40 bytes at `$0080`, the NMI handler's page 168 bytes instead of 160; every RAM variable placed after them moves by 8 bytes), and the operand of a compare or an arithmetic operation is taken in place from an immediate, a frame slot or a named variable, as it was from an indexed one (`lda SRC / sta T / lda Y / op T` becomes `lda Y / op SRC`) (qbe `650a80e`). Measured on two games built on the SDK: 1.42 % and 0.53 % of their busy time per game step, code 0.7 % and 0.6 % smaller, state identical at every step; no gapbench row moves. `QBE_LF_WORDS=16` and `QBE_NO_PEEP_FUSE_SRC=1` turn each part off for a measurement. Hand-written assembly may use the 40 bytes of `tcc__lf` as scratch (`compiler/ABI.md`).
- perf(compiler): a dense `switch` is a jump table (qbe `a0c9619`, lot L2). The compare tree cproc builds stays in the IR; the back end recognises a region of blocks that only compare one 16-bit value with constants and branch, evaluates it on all 65 536 values, and emits `lda / [sbc #min] / cmp #range / bcs default / asl / tax / jmp (table,x)` with the table in the function's section, equal to the tree for every value by construction. Taken from 4 cases and 4 compares, with at most 3 slots a compare (1 024 at most); a chain of `if (v == k)` on one value is taken the same way; a range test, a sparse `switch`, three cases or fewer and a 32-bit value keep their compares. Measured on luna, master cycles saved a dispatch (all cases and the default, a case returning a constant) and bytes of the function, tree -> table: 4 cases +47, 60 -> 42; 8 cases +78, 96 -> 66; 16 cases +135, 171 -> 114; 32 cases +216, 324 -> 210; 100 cases +379, 978 -> 618; 8 cases a stride of 6 apart +175, 146 -> 136 (a stride of 7: 150, larger, refused). `devtools/gapbench` `state` 22 753 -> 21 826 master cycles (C/asm 1.41 -> 1.35), weighted mean 2.00 -> 1.99; `devtools/sdkbench` `switch` 880 728 -> 664 268, total -65.3 % -> -65.4 % against PVSnesLib. The 65 examples: 205 443 bytes of code instead of 207 937 (sum of the `.text.*` sections of their `.sym`), 53 smaller, none larger, 65 of 65 MATCH frame for frame (`testing/diff_corpus.py`). `QBE_NO_JUMP_TABLE=1` turns it off, `QBE_JT_TRACE=1` says per `switch` why it was taken or not. New compiler checks `jump_table`, `jump_table_off`, `jump_table_tree`, fixture `testing/fixtures/compiler/jump_table` (every shape taken or refused, swept against a host model, main loop and NMI); `testing/difftest_stmt.py` draws switches of up to 12 cases, dense, with holes, sparse, negative, offset, on bytes and on 32 bits.
- perf(lib): `memset` fills from 20 bytes up with absolute indexed word stores, the data bank set to the destination's bank, 16 a turn, the first turn entered part-way: 3.6 CPU cycles a byte instead of 8 through the long pointer, which stays for the shorter counts and for a destination in the first 30 bytes of its bank (where the index moved back for the first turn would carry into the previous bank). Measured on luna, master cycles of a call (C call included) on a FAR buffer: 256 bytes 16 998 -> 9 046, 4 096 bytes 254 256 -> 116 464 (61.8 -> 28.0 master cycles a byte on a long fill), 64 bytes 5 158 -> 3 666; 16 bytes 2 198 -> 2 252 and 4 bytes 1 438 -> 1 492 (the threshold test). `testing/fixtures/stress/string_block` checks it from the start of bank `$7F` and up to its end; it failed on the first version, which moved the data bank back with the index and left it there for the following turns (14 bad cases). 59 -> 230 bytes.
- perf(lib): `memcpy` and `memmove` copy with the CPU's block move (`mvn`, `mvp` for memmove's backward copy) from 12 bytes up (14 backward), 7 CPU cycles a byte instead of 11.5 for the word loop through the two long pointers, which stays for the shorter counts. The banks of `mvn` are operands of the instruction and the library is in ROM, so each call writes the four bytes `mvn`/`mvp`, destination bank, source bank, `rtl` on the stack and runs them there: the CPU fetches the instruction again for every byte it moves, and a copy at a fixed address would be rewritten under a running move by an NMI callback calling `memcpy` too. Measured on luna, master cycles of a call (C call included) between two FAR buffers: 256 bytes 24 376 -> 15 350, 4 096 bytes 372 496 -> 221 070 (90.7 -> 53.6 master cycles a byte on a long copy), 64 bytes 6 960 -> 5 086, 16 bytes 2 656 -> 2 510; memmove the same in both directions; 4 bytes 1 480 -> 1 534 (the threshold test). The thresholds are the measured break-even points. `devtools/gapbench`: the library's `memcpy` of 256 bytes from low RAM to a FAR buffer, 24 276 -> 15 266 master cycles SlowROM (the C loop 22 276, hand-written `mvn` 13 842). New stress fixtures: `string_block` (every length 0..40 and 255 to 4096, both parities, plain RAM, FAR RAM, bank `$7F`, ROM, guard bytes, return value, data bank on return, overlapping moves; it fails with a block move one byte too long or a data bank left changed) and `string_nmi` (the three functions in an `nmiSetLag` callback while the main thread is inside its own long ones, about 500 times in 2 200 frames; with the instruction at a fixed address the ROM crashes at frame 78). memcpy 55 -> 110 bytes, memmove 109 -> 148.
- perf(lib): `oamHideRange()` costs 4,614 master cycles for 32 sprites instead of 9,820, 10,158 for all 128 instead of 35,052, and about 58 a sprite past the first few instead of 263 (SlowROM, the call included; `devtools/libbench` rows `hiderange`, and the new `hide1` and `hide128`). One sprite: 1,966 to 1,710; four: 3,932 to 2,754. The loop compared and stepped an index for every sprite and walked the high table a byte at a time with a branch per byte. The low table is now a run of 64 `sta dp,x` with the direct page on the OAM shadow (38 mclk a sprite), entered part way so that only the stores wanted run (twice, 256 bytes apart, past 64 sprites); the high table is written a word (eight sprites) at a time with `ora #$5555`, a mask from a table at the two edge words; under three sprites, the loop of `oamHide()`'s stores. Same effect, byte for byte: the libtests vector that compares the call with the written-out definition and with a loop of `oamHide()` on a patterned shadow gets two cases (all 128, and 91 from 30, which takes both passes), and passes before and after; it fails with one mask of the table wrong. 391 bytes of ROM more (179 to 570, the 32 bytes of masks included, in the function's own section so that `wlalink -d` drops them with it).
- perf(lib): the map engine builds a new column at 380 master cycles an entry instead of 940, and a new row at 385 instead of 911 (SlowROM, set-up included). `examples/maps/map_scroll` walking right: 27,254 to 11,020 a column of 29 entries, worst frame of a walk right and back 43,500 to 27,942 mclk; `examples/demos/platform_objects` over its playthrough input: worst frame 145,456 to 137,100. New `devtools/libbench` rows `mapcol` and `maprow` (one `mapUpdate()` that streams a column, a row): 29,403 to 13,158 and 32,337 to 14,981. Both loops switched the data bank and recomputed the source address at every entry, with a wrap test per entry. The column is now unrolled (each copy writes a constant address, the data bank is set once to the map's, A and the index registers stay 16-bit), the row is one or two runs walked by one index for source and destination, and the ring's wrap is resolved when the strip is built: the column buffer holds the column top to bottom and `mapVblank()` sends it in one or two transfers (rows c0-31, then 0 on). Same API, same pictures: luna diff finds `map_scroll` identical on 196 frames of a walk right then left and `platform_objects` on 225 frames of its playthrough (which streams rows), `testing/diff_corpus.py` MATCH on both. Off screen, the three tilemap rows a column does not cover keep what they held instead of three stale words of an earlier column. 829 bytes of ROM more (`.maps0_text` 1,615 to 2,444), 6 bytes of bank $7E RAM. New check in `testing/fixtures/libtests`: a camera walk of 49 steps over a map made by formula (both rings' wraps, the four directions, a diagonal) and every one of the 957 tilemap words of the final window compared in VRAM with the formula; it passes on the engine before and after, and fails on three broken variants (the flip mask widened, the row's second run skipped, the column's second transfer skipped). `devtools/libbench/run.py` compares block labels without their number, which the compiler counts across the file: the same block of `main` was `main@while_body.235` in one ROM and `.250` in the other, and a row added before `main` counted 1,280 mclk a repetition of it as a cost; a row PVSnesLib was not measured on prints a dash.
- chore(tests): luna pin v1.40.0 -> v1.43.0 (S-DSP stepped per SPC cycle like ares and Mesen2, joypad auto-read 4224 clocks, `race-sweep` in the next tag). `audio.json` recaptured (7 of 9 hashes moved; the same ROM on v1.40.0 and v1.43.0 differs by 0.67 % RMS at most per 500 ms window, though thousands of samples differ by more than the 99 LSB luna announced on three examples, reported to luna) and `wram.json` (12 of 65 streams; ROMs and frames unchanged; reason in `WRAM_JOURNAL.md`).

### Added
- feat(lib): `oamPlaceWorld()` places sprites of two sizes in one drawing order. `OamWorldBatch` gets two optional fields at its end (offsets 0 to 27 unchanged, asserted): `big` (offset 28), one byte per sprite, 0 small (`size` pixels) and any other value large (`size_big`, offset 32, pixels). Each sprite is culled at its own size and the call writes the size bit of every slot of the batch: set for a placed large sprite, clear for a placed small one and for every hidden slot. A batch without `big` (a static one written with 8 or 9 initialisers has it 0) takes the paths it took, which leave the size bits alone. Asked by a game that sorts 16x16 and 32x32 sprites into one depth order: two calls of one size each put the sprites in OAM order by size. Measured (`devtools/placebench`, new `mix` rows, SlowROM): without `order` 1 086 master cycles a placed small sprite, 1 195 a large one, 768 a hidden one (with `order` 1 272, 1 381, 953; FastROM 946, 1 041, 669), a call of one sprite 6 838 (a batch with `big` always takes the group path). The one-size call pays the test of the pointer, 108 master cycles a call and nothing a sprite (939 and 588 a sprite, as before). ROM: the section grows from 7 751 to 12 970 bytes (`SUPERFREE`). With `big` the call uses all 40 bytes of `tcc__lf` (30 without). Tests: `testing/fixtures/libtests` (ten sprites of both sizes around the four edges, with and without `order`, against a C model of the contract and pinned by hand), `testing/fixtures/stress/world_place` (its 10 000 random batches now draw `big` absent, in RAM or in FAR RAM, with any byte, and `size_big` 8 to 64); each fails with one of three faults put in the new path (the size bit never set: 9 715 bad bytes in `world_place`; a large sprite's x tested at the small size: 27 598; a hidden slot keeping its size bit: 24 657). Not done: two line bounds for the screen test (the direct page has no room left for their constants without a slower path; a game hides such a sprite after the call, `docs/tutorials/sprites.md`).
- feat(lib,tools): scrolling in eight directions over a map with more 8x8 characters than VRAM holds: the optional module `tilering` (`<snes/tilering.h>`, `LIB_MODULES += tilering vramqueue`) and its converter `opensnes-tilering`. A tilemap entry names 1,024 characters; a hand-drawn map often has 1,200 to 1,600, while the screen shows 300 to 450 at once (the request of two games, at 1,115 to 1,646 per map). `opensnes-tilering convert` keeps each character once, mirrored copies merged (the 16-bit map word carries the flips: character in bits 0-11, priority 13, flips 14-15; the palette is the character's), numbered by first appearance row by row from the bottom, the map in 32 KB parts of whole rows, and measures over every position of the window the worst characters in view, the worst new ones in a row and in a column (`inspect`). The module keeps a ring of slots in VRAM given by the caller (`tileRingInit()`: where, how many, the work areas): a count per slot, a slot at 0 keeps its character until the cursor that hands out free slots in sequence comes back to it; `tileRingUpdate()` moves a 33x29 window over a 64x32 tilemap one column and one row at most a frame and notes in the VRAM queue the new characters (staged in WRAM by DMA, one transfer per run of slots; or straight from ROM, one per run of characters, without the 2 KB buffer) and the tilemap column and row; `tileRingFill()` loads a screen in force blank; `tileRingCost(dx, dy)` gives the most characters a frame can bring at a speed. No budget imposed: the game reads `vramQueueCost()`. The cell loops are assembly (`tilering_cells.asm`): compiled from C a cell cost 4,500 master cycles and a diagonal step 80 % of an NTSC frame, with 318 lag frames over the example's course; now about 1,000 a cell and none. New example `examples/scrolling/tile_ring` (an invented archipelago of 1,433 characters, a ring of 640, a 1,052-frame course at 3 to 7 px a frame with 5 + 5 diagonals, every picture checked against the source PNG during development): 21 new characters at most a frame, flushed in 7,994 master cycles staged or 19,270 direct, plus the NMI handler's 6,216: 28 % and 51 % of the NTSC blank (50,468), 12 % and 21 % of the PAL one (118,668); the module's own work peaks at 276,536 master cycles in a frame (77 % of an NTSC frame), about 100,000 for a frame that crosses a column. Tests: `testing/tile_ring_budget.py` (in `make tests`: the worst flush plus the worst NMI against the blank, NTSC and PAL, both modes, and no lag frame), manifests `scrolling_tile_ring`, `_pal`, `_direct` (no character starved, no transfer refused, the figures of the lap, the flush's last line within the blank), golden suite of the tool (byte goldens, every conversion decoded back to the PNG's pixels and its numbering checked, a 1,505-character map in two parts of characters and two of map, five refusals). The map is drawn by `devtools/art_assets/tile_ring.py`.
- feat(lib): a command queue for audio, `audioQueueStopVoices()`, `audioQueueSetVolume()`, `audioQueueSetVoicePitch()`, `audioQueueCount()` and `audioQueueDrain(max)`. A game loop slower than the music queues what to do (16 orders, the 17th refused with `AUDIO_ERR_NO_MEMORY`) and an `nmiSetLag()` callback sends them without waiting, one sender. A lock on the ports `$2140-$2143` is shared with the commands, `audioSetVoiceVolumePitch()` and the sample loader (every block of a load, whole): a drain from the interrupt sends nothing while the interrupted code writes the ports, and tries again at its next call, so a load in steps and a drain from a callback can share the ports. Cost: one byte of RAM and an increment and a decrement per command (the WRAM map of every ROM that links `audio` moves, `baselines/wram.json` re-captured). Fixture `testing/fixtures/stress/audio_queue` (capacity, one order a frame, a 3 000-byte stepped load against the callback: whole and no error; `FAULT=1` makes the drain ignore the lock and the load fails).
- feat(lib): `audioCommandDone()` says, without waiting, whether the sound CPU has taken the last command: one read of the acknowledgement port, 1 when it has (the command is then forgotten, as the next send would have) or when none is pending, 0 while it has not. It never loops, sends nothing, writes no port and counts no error. A game that spreads its audio commands over frames, from its main loop or from an `nmiSetLag()` callback (one sender), sends on a 1 and never spends the frame in the next command's wait. Linked only when called: the 65 examples' ROMs are byte-identical. Fixture `testing/fixtures/stress/audio_done` (luna manifest): 1 with nothing pending, 0 right after `audioStopVoices()` then 1 after 6 to 7 calls, the next send after a 1 does not wait (3 scanlines with the measure against 5 right after the stop), an `nmiSetLag()` callback sending on each of 120 lag frames, `audio_error_count` 0; `make FAULT=1` (a function that always reads 1) fails it.
- docs(lib): the audio functions are callback-safe with ONE sender. `audio.h` said "main thread only"; what holds is that the commands write the APU ports by long address and keep their state in WRAM below `$2000`, so an `nmiSetLag()` callback that is the only sender may call the posted commands (volume, stop, note start, pitch, envelope, pan, echo on/off) and the mirror reads; the header lists them, and lists what must stay out of a callback (`audioInit()`, the loaders, `audioGetVoiceState()`, `audioSetEcho()`, `audioSetEchoFilter()`, `audioReleaseEcho()`: they wait for a reply or stream). Fixture `testing/fixtures/stress/audio_nmi` (luna manifest): the same 64-step script run from a lag callback while the main thread is busy (a 32-bit chain checked every round) and from the main thread, every call `AUDIO_OK`, `audio_error_count` 0, the sound CPU playing voices 3 to 7 only, the two mirrors equal; `make FAULT=1` (the main thread stops every voice beside the callback) fails it. No library code changes: 0 ROMs differ.
- test(tests): `testing/fixtures/compiler/far_bank7f`, C objects in WRAM bank $7F placed by a hand-written `.RAMSECTION "x" BANK $7F SLOT 3` and declared `extern FAR` (`u8`, `u16`, `u32`): direct symbol, `sym[idx]`, run-time `FAR` pointer, pointer parameter, `memcpy` from ROM and `memset`, a `$7E` and a `$7F` object at the same offset in one function, an offset above $8000, neighbours that do not overlap, a bank-0 control (35 cells); `docs/tutorials/far_ram.md` says how to use bank $7F.
- feat(tools): `opensnes-rom place` and `opensnes-rom check --objects linkfile`, the static frames at link time, not run by the build yet (`docs/tools/opensnes-rom.md`). `place` reads the call graph of the objects the link takes and writes the window `sframe.asm`, or refuses a function with a static frame that can be active twice and writes nothing; `check --objects` reads the same objects from their instruction lines, compares them with the call table the compiler now writes into every `.c.asm` (comment lines, frames on or off), and refuses overlapping live frames, a re-entry, a frame past `$FF`, on another direct-page block or past the NMI page. No function has a static frame yet: the 65 examples' ROMs are byte-identical, `place` writes an empty window for each and the check passes. The library ships its objects' texts (`X.c.asm`, `X-asm.text.asm`) and a project's `crt0.o` keeps `crt0.text.asm` beside it. `devtools/sframe/test_sframe_link.py` (in `make tests`) runs both on the corpus, provokes `QBE_SFRAME_FAULT=noedge` and compares `place --what-if` with the S0 count on every example (65/65 under both closure models).
- test(devtools): `devtools/gapbench` (`make bench-gap`, `--check` in `make tests`): twenty routines of the kind a game runs every frame, each in C and in assembly written by hand on the same data, timed on luna, both leaving the same checksum; eight of them on patterns read in shipped games. The mean weighted by real games' profiles is 2.24 at the start; no routine may get slower than `baseline.json`. Replayed on a second emulator: same checksums, 0 master cycle of difference a row
- feat(lib): `oamSetAttr(id, x, y, tile, attr)` (sprite.h, module `sprite`) sets a sprite whose attribute byte the game keeps composed (vhoopppc, as `OAM_ATTR()` builds it, bit 0 being bit 8 of the tile): the tile's low byte and `attr` are stored as given, x, y and the ninth x bit as `oamSet()` stores them, the size bit untouched, an id of 128 or more refused. `oamSet()` composes the byte from three of its seven arguments at every call; three shipped games whose assembly was read for comparison all keep it ready in their data. 1,582 master cycles a sprite against 2,030 for `oamSet()`, the call included (`devtools/libbench`, new row `oamattr`; SlowROM); 86 bytes of ROM, linked only by a ROM that calls it. `examples/sprites/animated_sprite` uses it (frame for frame identical over a walk in the four directions, 134 frames compared with luna diff). The libtests vector compares it with `oamSet()` on six sprites (both x halves, every flip, tile bit 8, palettes, priorities) on a patterned shadow, the refused id and `oam_max_id`; it fails when bit 0 of the byte is dropped. Measured beside it (new rows `oamfast`, `oambatch`): the `oamSetFast()` macro costs 2,588 a sprite, more than the call, and `oamSetXYFast()` 1,916 against 1,327 for `oamSetXY()`; `oamSetBatch()` with tile and attribute arrays 1,146. `sprite.h`, `docs/PERF.md` and the animation tutorial said the macros saved the call and were the way for many sprites; they now give these figures.
- test(tests): `testing/fixtures/stress/timing_probe`, a ROM whose backdrop colour is the scanline its NMI callback runs on (read from OPVCT), added to the corpus of the second-emulator comparison: a one-line fault of the NMI (225 -> 226 in a throw-away copy of luna) was seen by none of the 25 example ROMs, a stabilised screen does not show it, and is seen by this one (luna's proposal, measured by luna).
- ci: a job compares the sha256 lists of the example ROMs of the four systems (Linux x86_64, Linux arm64, macOS, Windows) and fails on any difference: since the stable section sort of `wlalink` the 65 ROMs are identical on all four (run 42865099453).
- test(tests): `testing/mesen2_corpus.toml`, generated by `devtools/gen_mesen2_corpus.py` from the console protocol table and the luna manifests: one screen per ROM (25 distinct ROMs of the 26 rows), the list the second-emulator comparison (Mesen2 against luna, kit's `mesen2_screens --corpus`, run by luna's session) reads. `row0 = 7` is the offset of Mesen2's core. `--check` runs in `make tests`.
- test(tests): the interrupt gate (`testing/race_gate.py`, fixture `testing/fixtures/stress/race_sweep`): `luna race-sweep` forces a NMI before every instruction of the 32-bit multiply and divide helpers and compares the stored results with the uninterrupted run. 353 addresses, 0 racy now; on the tree before `76adcdb0` 135 of 141 (multiply) and 193 of 206 (divide). Needs a luna with `race-sweep` (the first tag after v1.43.0): until the pin carries it, the step says SKIPPED and the gate is not armed.
- test(tests): every rewrite of `testing/baselines/wram.json` now leaves a line in `testing/baselines/WRAM_JOURNAL.md`: `wram_regress.py --update` refuses to run without `--why TEXT` (the reason and the evidence the drift is benign; `--caught` marks a real defect the oracle found), and `devtools/check_wram_journal.py` (in `make lint`) refuses a `wram.json` whose hash is not the last line's. `--stats 30` counts the month's rewrites and catches. The independent review counted the oracle rewritten by 168 of 747 commits with one known catch; the journal makes the ratio visible. Three past rewrites are backfilled.
- test(ci): every CI platform hashes its example ROMs after the build (`devtools/rom_hashes.py`) and `devtools/compare_rom_hashes.py` compares the lists, to answer a question nobody had asked: do clang on Linux and macOS and the MSYS2 toolchain produce the same bytes for the ROMs the release zip ships? Measurement only. `rom_sha256` in `testing/baselines/baselines.json` is read by nothing and is stale for all 65 examples.
- test(tests): the 952 refusals of the torture suite are tagged and read (`testing/torture/README.md`): 220 pre-C99 C, 164 `long long`, 76 floating point, 69 struct by value, 66 GNU builtins, and 14 `compiler-internal` — the compiler failing on its own on C it should take (8 assertions in `emitdata`, one `SIGSEGV`, 3 "slot is read but never stored", one undefined SSA temporary, one function too large for the backend), loud but defects. Most assertions come from `vector_size`/`mode` being ignored.
- test(tests): C conformance on the target, `testing/torture` (`make test-torture`, weekly `torture.yml`). The 1 701 programs of gcc's `gcc.c-torture/execute` (GPL-3.0: fetched at a pinned commit by `run.py --fetch`, never committed) are built by `cc65816`, run on luna and judged by a result word in WRAM; `expected.txt` is the status of each, and a test that passed and no longer does fails the run (shown to fail on a test forced to PASS). First measure: 714 pass, 17 fail, 18 do not build, 952 are refused by `cc65816` (`long long` 164, K&R 209, struct by value 69, `va_start` 49, `asm` 42, GNU attributes 32, VLA 19, nested functions 13 ...: loud refusals, not silent miscompilations). The 17 failures are explained one by one in `expected.txt`: ten tests need a 32-bit `int`, others a gcc builtin, a 500-deep call chain, an evaluation order gcc chose, or a plain pointer to a string literal (the documented bank limit); none is an arithmetic or control-flow miscompilation. Two of them exposed a real defect, now in `KNOWN_LIMITATIONS.md`: the GNU attributes `mode` and `vector_size` are accepted and ignored (`sizeof` 2 where GNU C gives 1 and 8). The whole suite is not in `make tests` (about 25 minutes); a frozen subset of 26 tests is (`--quick`, about a minute: any difference from `expected.txt` fails), and it was shown to fail with `fdcda7c8` undone (10 pinned refusals change, two tests then fail at run time) and with `ee5b8636` undone (`own/hex-escape-stops`, a test of ours, since no gcc test exercises it).
- feat(lib): `audioStopVoices(mask)` keys off any set of voices in one command (bit n = voice n), where a loop of `audioStopVoice()` sent one command per voice and waited for each to be taken before the next. A mask of 0 sends nothing and returns `AUDIO_OK`; the other returns are those of `audioStopVoice()`. `audioStopVoice(v)` and `audioStopAll()` are now `audioStopVoices(1 << v)` and `audioStopVoices(0xFF)`, same commands, same returns. Asked by a game that sends its audio orders from a VBlank callback and stops up to four voices a frame. Measured on luna up to the end of a state read that follows (`testing/fixtures/stress/koff_hold`): the read alone 7 scanlines, four voices stopped by one `audioStopVoices()` then the read 11, by four `audioStopVoice()` then the read 25 (53 with the former hold below).

### Changed
- perf(lib): the audio driver holds a key-off 132 SPC700 cycles instead of 582 before it clears KOFF and takes the next command (`KOFF_HOLD_TURNS`, 21 turns of its `dbnz` loop instead of 96: 6n + 6 cycles). The S-DSP reads KOFF once every other sample, 64 cycles (fullsnes, KON/KOFF notes: polled at 16 000 Hz; snesdev wiki, S-DSP registers: clearing KOFF too early can leave the voice keyed on): 132 is twice that. The comment that called 96 turns "about 2 DSP sample periods" was wrong by a factor of 9 (18 samples). Holds measured with `luna state --dsp-trace` (the KOFF write to the write of 0): 582 cycles before, 132 after. A stop followed by another command costs about 7 scanlines less (a stop then a state read: 17 to 11 scanlines; examples/audio/sfx_voices's stop+play pair on one voice: 18 to 12). The new stress fixture `testing/fixtures/stress/koff_hold` sweeps 1024 key-offs of pseudo-random masks over every phase of the 64-cycle period (all 64 phases hit, 9 to 29 times each) and reads every voice's envelope back: 0 voices left playing with 21 turns or 10 (66 cycles), 326 of 4181 with 9 turns (60 cycles), 653 with 8 (54 cycles) — the 64-cycle bound, measured; built against a library made with `AUDIO_KOFF_HOLD_TURNS=8`, its manifest fails on `r_not_cut`. The audio hashes of `testing/audio_regress.py` do not move (7 of 7 MATCH: none of its captures stops a voice before frame 300); `luna diff --audio --align-onset` of the ROMs before against after: soundboard and sfx_from_wav 0.00 %, sample_swap 0.04 %; sfx_voices DIFF 7.76 % in one window, the 500 ms after its final `audioStopAll()`, which holds only 197 samples of release tail (RMS 230 against about 8 300 in the windows before, all within 0.12 %): the DSP receives the same 2 352 register writes in the same order, moved by -834 to +48 SPC cycles, so the seven voices' waveforms are at another phase when the release cuts them; the last sound sample is the same (sample 160 197) in both.

### Fixed
- fix(compiler): the GNU attributes whose omission changes the program are refused instead of skipped (cproc `82e1c1d`). cproc skipped every attribute it did not know, which is right for the hints (`noinline`, `unused`, `format`) and compiled a different program without a word for the others: `sizeof` of a `mode(QI)` type was 2 (GNU C: 1), of a `vector_size(8)` type 2 (8); `alias` made an object of its own, `cleanup` never called its function, `section`, `noinit` and `persistent` placed and initialised the object like any other, `ms_struct` gave `sizeof` 2 where the Microsoft layout gives 4, `scalar_storage_order` stored members little-endian. Each is now refused with `GNU attribute 'X' is not supported: <why>`, in every spelling (`__mode__`, `[[gnu::mode(QI)]]`); `ext_vector_type` with `vector_size`. Left skipped, measured harmless or loud: `weak`, `ifunc` (the link fails), `may_alias`, `noreturn`, `naked`, `transparent_union`. Nothing in the SDK uses a refused attribute: the 65 example ROMs are byte for byte those of the previous compiler, and `testing/diff_corpus.py` 65 of 65 MATCH. Eleven new negative fixtures (`cases/negative/gnu_attr_*`), all failing with the previous cproc. In `testing/torture` (1 702 tests), 52 statuses move, all to `REFUSED gnu-attribute`: the two failures that found it (`20020108-1`, `scal-to-vec2`), three that did not link (`alias-*`), 39 refused before for another reason, and 8 that passed with the attribute ignored, by luck (an enum of 2 bytes where `mode(byte)` asks 1, vectors of 2 bytes): PASS 715 to 707, FAIL 17 to 15, NOBUILD 18 to 15, REFUSED 952 to 965. `KNOWN_LIMITATIONS.md` lists the refused attributes in place of the "accepted and ignored" entry.
- fix(ci): the functional job (Linux) has 35 minutes, not 20. On x86_64 it took 10 to 12 minutes on most pushes and 15 to 19 on others; on 2026-11-09 it was cancelled at the limit and the README badges went red. The arm64 job of the same run took 13.
- test(tests): `audio_regress.py` covers every audio example: `sample_swap` and `sfx_voices` joined the seven already hashed (nine ROMs in all, the seven existing references unchanged on ROMs rebuilt with the shorter key-off). Three documents gave three counts of the examples it covers (`eleven`, `ten`, `eight`, the last naming examples merged in October) while it hashed seven; none gives a number any more, the `EXAMPLES` table is the list.
- docs: the front page says what the CI does. It said macOS and Windows were "CI-enforced" with "the full functional test suite" on all three platforms (README, ROADMAP); the workflow builds every example there, boots each ROM on luna and tests the shipped archive, and runs the visual and functional comparisons on Linux (x86_64 and arm64) only. The measured-workloads headline said 62 % where the table of `docs/BENCHMARK.md` gives -63.4 %: now 63 %, and a new doc-drift anchor (22) compares those headlines with the table's Total row. Four orphan audio screenshots (`audio_echo`, `audio_pitch_mod`, `audio_play_noise`, `audio_snesmod_sfx`: examples merged in October, referenced by no baseline) are removed.
- fix(build): `make tests` runs the three measured benches the CI runs after it (`devtools/cyclecount/bench.py`, `devtools/sdkbench/run.py --check`, `devtools/libbench/run.py --check`, about 20 s together). They were CI-only, so a green `make tests` could be red there: the label `vblank_wai` added to `WaitForVBlank` split its symbol, `luna profile` credited the halted cycles of a frame that only waits to it, and libbench read 357 226 cycles of "idle" instead of 5 852 on all platforms. `libbench` now counts `vblank_wai` as idle.
- fix(runtime): `WaitForVBlank()` no longer loses a frame when the NMI lands between its store of `vblank_flag` and its `wai`. The NMI did the VBlank work and cleared the flag, the `wai` then slept through to the NEXT NMI, which found the flag at 0 and counted as a lag frame: a frame lost, and an `nmiSetLag()` callback run, with the main thread on time. A window of one instruction, so rare: found by a game's long run (one audio order late in 6 709). Reproduced by the new fixture `testing/fixtures/stress/wait_race`, whose main loop calls `WaitForVBlank()` over 9 600 phases of the frame (a 5-cycle step per frame) and tells a real delay (lag frame first) from the lost wake-up (a work frame, then a lag frame, in one call): 1 lost wake-up in 9 600 before, 0 after, on the full sweep; the manifest sweeps the 600 phases around the NMI instant (red before, green after, 21 s). The NMI handler now recognises that it interrupted the `wai` (return address and bank, `vblank_wai`) and returns past it. Cost: about +80 master cycles per NMI (11 CPU cycles), measured by `testing/nmi_budget.py` on the corpus (7 676 to 7 760 for the dynamic-sprite example, 7 668 to 7 752 for the map scroll); the references of that budget are re-measured. Every example is identical frame by frame (`testing/diff_corpus.py`, 65 of 65 at frame 200, tolerance 0). The audio hash of six examples moved with the NMI's phase; `luna diff --audio --align-onset` of the ROM before against the one after: MATCH for five (delta 0.85 % at most, shift 4 samples at most) and, for the Super FX skeleton, 2.15 % in one 500 ms window with the same 290 frames and 27 lag frames at frame 300: its 31 note-on events are in the same frame, voice, sample, pitch and volume, and move by 128 SPC cycles (0.125 ms) at most. The audio and per-frame WRAM baselines are re-captured. Compiler hunt: `difftest.py` and `difftest_stmt.py` 2 000 seeds clean.
- fix(tools): `--version` of `opensnes` and of every `opensnes-*` tool names the SDK release and the commit that built it: `opensnes-rom 1.0.0 (OpenSNES 0.55.0, commit 0621c14c)`, with `+dirty` after the commit when the tree had uncommitted changes and `unknown` outside a git checkout. The tools used to print their own number, `1.0.0`, with nothing tying a report to a build. The tool's own version, and the JSON and generated files that carry it, are unchanged. New check `devtools/check_tool_versions.py` in `make test-tools` (with unit tests that see it fail): a binary of `bin/` without the SDK version of `snes.h` is a stale or foreign build.
- fix(ci): the CI no longer needs GitHub's download servers when its caches are warm. The Lint and docs-deploy workflows cache the Doxygen archive, the Lint workflow caches the cppcheck it builds (into the runner's home, no `sudo`), and the Windows legs of the build and release workflows use the MSYS2 that ships with the runner (`release: false`) instead of downloading its installer. On 2026-11-08 release assets and source archives answered 502/503/504 for about an hour: seven runs red, a release held back. New check `devtools/check_ci_downloads.py`, part of `make lint` with unit tests that see it fail: any `curl` or `wget` in `.github/workflows/` or `scripts/` needs `--retry`/`--tries`, or a `# retried: <what>` note when a loop retries it (`install-luna.sh`).
- fix(runtime): a 32-bit multiply, divide or remainder in an `nmiSetLag()` or
  `nmiSet()` callback no longer corrupts the 32-bit calculation the callback
  interrupted. `KNOWN_LIMITATIONS.md` and `interrupt.h` said plain C `*` `/` `%`
  were callback-safe; that held for 16 bits only: `tcc_mul32` and the 32-bit divides
  used the hardware unit and shared RAM (`mul32_hi`, `div32_qh`, `div32_rl`,
  `div32_rh`, the divide's working words) without looking at `in_nmi_ctx`. Measured
  before, on 10 000 iterations with a callback doing the same operations: 208 wrong
  32x32 products, 121 wrong 16x16 products, 278 wrong quotients, 378 wrong
  remainders, 521 wrong signed quotients; after: 0 of each. Now, in a callback,
  the multiply takes a software path (shift and add, no hardware unit), and the
  first 32-bit call of the callback saves the four result slots, which the NMI
  handler puts back when the callback returns; the divide also saves and restores its
  working words. Cost outside a callback, measured with `luna profile` over 1 000
  iterations: +50 master cycles per `tcc_mul32` call (4 154 to 4 204 per call, 1.2 %),
  +60 per divide or remainder (0.75 %). The four result slots move to the startup
  code (8 bytes there before only in a ROM that linked the helpers) with an 8-byte
  save area: 16 bytes of WRAM in every ROM; the per-frame WRAM baseline
  (`testing/baselines/wram.json`) is renewed for that new memory map, every frame
  hash and every manifest unchanged. An `irqSet()` handler is assembly and is not
  protected: it must not call the runtime nor use the hardware multiplier (measured:
  a handler multiplying on every scanline made 9 369 of 10 000 main-thread products
  wrong); `interrupt.h`, `KNOWN_LIMITATIONS.md` and the HDMA tutorial say so. New
  fixture and manifest `testing/fixtures/stress/rt32_nmi`. The text of `CLAUDE.md`
  and `docs/TROUBLESHOOTING.md` on the bank-blind read check now says what
  `KNOWN_LIMITATIONS.md` already did: it does not see a plain pointer that travels
  between files.
- fix(ci): the cppcheck download of the Lint workflow retries five times, ten seconds apart, like the Doxygen one.

## [0.55.0] — 2026-11-08

`ppuReset()`, `lzssDecodeRam()`, `audioLoadSampleAt()`, `oamSetBatch()` and the
`vramQueue*Within` guards join the library, `opensnes budget --frame` measures a
frame in luna, plain LoROM goes up to 4 MB, and the compiler folds constant
divisions. Everything below is what `[Unreleased]` held.

### Added
- feat(lib): `ppuReset()` (console.h, module `ppu_reset`) puts the PPU back to its power-on state between two screens: HDMA stopped, every write-only register from `$2100` to `$2133` at the value crt0's InitHardware writes (forced blank, BG mode 0, all bases 0, horizontal scrolls 0 and vertical -1, the identity Mode 7 matrix, windows and color math off, TM = BG1), the library's shadows back to their value at `main()` (brightness 15, scrolls, BG12NBA/BG34NBA, SETINI, mosaic, color math, windows, Mode 7 scale and angle, HDMA state, a running fade stopped), `oamClear()`. VRAM, CGRAM and OAM contents, NMITIMEN and the audio are not touched. COLDATA gets `$E0` (fixed colour black), not crt0's 0, which selects no plane. 283 bytes of ROM, 167,832 master cycles a call (145,816 of them `oamClear()`); a ROM that lists the module without calling it is byte-identical to one that does not list it (the table sits in the function's SUPERFREE section: a C `const` table goes to a SEMISUPERFREE section, which `wlalink -d` never discards). New example `basics/ppu_reset` and manifest `basics_ppu_reset`: the PPU registers and the shadows read at `main()` and right after the reset are equal; without the call, 80 asserts fail. The shadows of the window module (`window_w12sel` …, were `static w12sel` …), `bg34nba_shadow`, `m7_scale_x/y` and `console_fade_active` (was `static fade_active`) are no longer `static`, so that the reset can reach them.
- feat(build): `ROM_BANKS` goes up to 128 on plain LoROM (4 MB). The code has been addressed from `$80` since 2026-10-26, so banks 126 and 127 sit at `$FE:` and `$FF:`, clear of the WRAM at `$7E`/`$7F`; the cap of 126 dated from the `$00` addressing. A 128-bank build of `audio/apu_switch` shows the same frame hash and the same audio as the 8-bank one, `opensnes-rom inspect` and `luna cart-check` find the checksum right. New fixture `libtests_bigrom` and manifest: a const table in bank 127 (`$FF:8000`) read back. Counts between that are not 2^k or 2^k + 2^j (126) leave a remainder that is not a power of two: the linker's checksum then differs from the emulators' (`$6013` against `$08FE`); `docs/tools/build.md` says which counts to prefer.
- feat(lib): `audioLoadSampleAt(id, spcAddr, brr, size, loop)` and
  `audioLoadSampleBeginAt(...)` (then `audioLoadSampleStep()` as before) load a sample at an
  address of the sound CPU's memory the game chooses: a resident set plus a swap area of
  fixed places, replaced during play. Any byte from $0B00 to the end of the sample area (a
  directory entry is two 16-bit addresses; no alignment); refused, with nothing sent, a place
  below $0B00, at or past the end, past $FFFF, on another loaded sample or on the load in
  steps (`AUDIO_ERR_NO_MEMORY`, as a size of 0, or under 3 in steps), a slot of 64 or more, the
  slot being loaded in steps, a second load in steps (`AUDIO_ERR_INVALID_ID`); a slot may be
  replaced in its own place, and is "not loaded" until its new entry is written. The bump
  allocator never goes back: a sample placed above its point raises it to its end, so
  `audioLoadSample()` always goes above; `audioUnloadSample()` gives back only what ends at
  that point. CPU side only, no driver change. 749 bytes of ROM in a ROM that calls both (530
  for `audioLoadSampleAt()` alone, 473 for the version in steps alone), about 20 scanlines to
  check the place; a ROM that calls neither is byte-identical (`audio/sfx_voices`,
  `audio/soundboard`, `audio/sfx_from_wav` rebuilt clean, and every other example). Measured
  on luna for a game that overwrites a place a voice may be playing: the release after
  `audioStopVoice()` lasts 133 scanlines (8 ms: E-8 a sample from $7FF), and the voice reads
  its sample meanwhile, so a stop just before the first step is heard (output differs from a
  control for 8 ms; stopped at scanline 200 then one VBlank, 2 ms); stop, then two VBlanks.
  A note on another voice stays in its frame during a load in steps (twelve in twelve); sent
  after a 192-byte step it goes 105 scanlines later, before it at its usual time. New example
  `audio/sample_swap`; manifests `audio_sample_swap.toml` (fails on a load one byte off, an
  overlap of one byte accepted, an allocator that goes back) and `audio_sample_swap_silence.toml`.
- feat(lib): `lzssDecodeRam(source, dest)` expands an LZ77 (tag 0x10) stream into RAM of any
  bank, $7E and $7F included, with the screen on: no PPU register written, interrupts left
  enabled, references copied by MVN for banks $7E/$7F and by a byte loop for any other bank
  (an overlapping reference gives the LZ77 result). Returns the bytes written; refuses (0,
  nothing written) a tag other than 0x10, a length of 0 or above 65535, an output past the end
  of the bank. Measured with `luna profile`, master cycles per output byte, SlowROM / FastROM:
  104 / 88 for literals only, 101 / 87 for long references, 163 / 139 for 2 bpp tiles (32768
  bytes from 17856; `lzssDecodeVram`, measured the same way on the 4 bpp tiles of
  `backgrounds/mode1`: 709). 376 bytes of ROM in a
  ROM that calls it, its own section: a ROM that calls only `lzssDecodeVram` is byte-identical
  (`backgrounds/mode1` checked). New example `memory/lzss_ram` (tiles into $7F and $7E,
  overlapping references, a reference cut at the end, the end of bank $7F, four refused streams;
  manifest `memory_lzss_ram.toml`, which fails on a copy one byte short, a memmove-style copy of
  overlapping references and a missing end cut).
- test(lib): the region gate. `libtests_region` / `libtests_region_pal` read back the header
  country byte (`$FFD9`, set by `ROM_REGION`) and `isPAL()`; three luna manifests assert NTSC build on
  NTSC (`$01`, 0), NTSC build on a PAL console (`$01`, 1: `isPAL()` reads the console, not the
  header) and `ROM_REGION=pal` on PAL (`$02`, 1). Header byte put back to the wrong value: the
  manifest fails.
- feat(lib): `vramQueuePushSpriteWithin(src, addr, size_px, budget)`: the budget guard of a
  whole sprite frame in one call. It notes every strip of the frame only if `vramQueueCost() +
  (size_px / 8) * (size_px * 4 + VRAM_QUEUE_ENTRY_COST) <= budget` (288 for 16x16, 832 for
  32x32) and the strips all fit in the queue; otherwise it returns 0 and changes nothing. Unlike
  `vramQueuePushSprite()`, it does not count a refusal in `vram_queue_refused` (a frame that
  waits for the next one is not a full queue), and a sum past $FFFF is a refusal, never a wrap.
  The budget is the caller's. Costs 140 bytes of ROM in a ROM that calls it; `libtests` asserts:
  fits exactly (16x16 and 32x32), one byte short, strips that do not all fit, saturation, under
  8 pixels.
- feat(lib): `vramQueuePushWithin(src, addr, size, step, budget)`: `vramQueuePush()` with the
  guard written once. It notes the transfer only if `vramQueueCost() + size +
  VRAM_QUEUE_ENTRY_COST <= budget` and an entry is free, otherwise returns 0 and changes
  nothing, and does not count a refusal in `vram_queue_refused` (a transfer that waits for the next
  frame is not a full queue). The budget is the caller's, so the policy stays with the game (the
  per-push budget refused in 01fe79bf decided by push order; this does not). Two games wrote the
  same guard by hand ten times each. Costs 81 bytes of ROM in a ROM that links `vramqueue`;
  `libtests` asserts: fits exactly, does not fit, full queue, the sum cannot wrap.
- feat(tools): `opensnes budget --frame [--frames N]` adds the cost of a frame to the
  report: luna profiles the ROM (20 frames of warm-up, then 300 by default) and
  the report gives the busy master cycles of the mean and of the worst frame
  (CPU, DMA, HDMA and DRAM refresh; the wait for the next frame is not counted)
  against the 357,365 of a frame, and the frames that lagged. `--json` prints a
  second object, `{"frame": {...}}`, after the report. Measured on the starter
  (3 %, 0 lagging frames) and on `sprites/sprite_swarm` (23 % mean, 24 % worst).
  `--from-frame F` starts the measure later, `--input SCRIPT` gives luna a joypad script
  (to reach a scene behind a menu), `--top N` lists the N functions that cost most.
  It also reports what the run wrote to VRAM and CGRAM from frame 0, the
  loading included (`luna state --vram-writers`, luna 1.43: distinct words and
  entries), which is what a scene really loads, where the static report adds
  every asset "if all were loaded at once"; a luna without the totals leaves
  those lines out. `sprites/sprite_swarm`: 15,264 VRAM words (47 %), 256 colours.
- feat(lib): two more refusals fire the in-ROM assertion channel (luna `--wdm-out`,
  a manifest's `wdm_empty`) besides being counted: every audio refusal
  (`audio_refuse`: a sample slot of 64 or more, a voice that does not exist, no
  SPC RAM left, a timeout) fires WDM $01, next to `audio_error_count`; and
  `bgSetMapPtr()` / `bgSetGfxPtr()` given an address their register cannot
  hold (a computed one: a constant is refused at compile time) round it down as
  before but count it in `bg_address_refused` and fire WDM $03. The 60
  examples fire none; `libtests` asserts both counts.
- feat(lib): a DMA transfer made with the screen on, outside VBlank, is no longer
  silent: `dmaCopyVram`, `dmaCopyCGram`, `dmaCopyOam`, `dmaCopyVramMode7` and
  `dmaFillVRAM` count it in `dma_unsafe_count` and fire WDM $02, which luna
  reports (`--wdm-out`, `wdm_empty`). The transfer runs as before. The test is the
  `setScreenOn()`/`setScreenOff()` shadow and HVBJOY bit 7, read twice: before the
  transfer starts, and right after the MDMAEN write, where the CPU resumes only
  once the DMA is over (IRQs masked for those few cycles) — so a transfer started
  in VBlank but too big for it is caught too, which the start alone missed:
  `dmaFillVRAM(0, 0, 0xF000)` with the screen on, called in VBlank, lost
  its second pass to active display and was not counted. A call counts once,
  however many passes it makes; a single transfer longer than the whole active
  display (about 38 KB) that ends in the next VBlank is not seen. Cost, libbench
  row `dma` (2 KB): 17,866 to 18,142 master cycles (+276, +1.5 %; the start
  check alone was +103), `vramc` (six 128-byte calls) +176 a call; the examples
  fire nothing; `libtests` asserts the start (active display, screen off,
  VBlank) and the end: started in VBlank with the screen on, a 0xF000-byte fill,
  a 32 KB copy and Mode 7's two 16 KB passes count one each, the same fill with
  the screen off, 2 KB and 4 KB count none (the 4 KB copy, from the line
  `WaitForVBlank()` returns on, ends seven lines before VBlank does). Without the
  end check the three long ones read 0. libbench's baseline is re-taken
  (`vramc` was past the 10 % gate of its old figure; OpenSNES is now behind
  PVSnesLib on `dma` and `vramc`, by 1.4 % and 1.3 %), and `baselines/audio.json`
  for `apu_switch`, `speech_synth` and `superfx_game_skeleton`, whose sound
  starts a few samples off (`luna diff --audio --align-onset`: MATCH, max delta
  0.14 %, shift at most 4 samples); `baselines/wram.json` too: the new
  `dma_end_armed` byte moves the RAM that follows it by one (`games/blocks`
  at frame 290: `$0534` is now the flag, `$C0` = HVBJOY when armed, and
  `hdma_enabled_state` moved to `$0535` with its value) and the stack holds
  other return addresses (`backgrounds/mode1`: only `$1FA2-$1FFB` differ).
- feat(lib): `oamSetBatch(&batch)` (opt-in module `sprite_batch`, header
  `OamBatch`) writes the OAM entries of N alike objects from parallel arrays
  (`x`, `y`, and `tile` / `attr` when given) in one assembly loop: no call per
  sprite, the ninth x bit through `oam_ext_tab`, the size bits and the tile and
  attribute bytes it is not given left alone. Measured on luna with the
  stand-alone scene of 32 and 64 identical objects (update + emission, slow
  ROM): emission of x and y only 2,256 to 741 mclk an object against
  `oamSetXYFast` in a loop (-67 %), x, y, tile and attribute 3,250 to
  1,098 against `oamSetFast` (-66 %); update and emission together 4,112 to
  2,602 and 5,099 to 2,959 mclk an object (-37 % and -42 %). The movement of
  the objects stays the game's. A ROM that does not list `sprite_batch` does
  not carry it. `libtests` asserts the bytes (ninth bit both ways, kept size
  bits, one pointer only, a start off a high-table byte, a cut at 127, count 0).
- feat(examples): `games/shard_dash`, a short game written across several files:
  one C file per screen (`title.c`, `play.c`, `result.c`), a screen layer
  (`screen.c`: VBlank wait, VRAM queue flush with a budget, non-blocking fades,
  pad edges, a per-image pump, a close hook), a versioned and checksummed save
  (`save.c`: absent or corrupt SRAM gives the defaults) and text helpers.
  Eight `luna test` manifests play it: each screen, the real fade (16 images,
  the pump running), a lost round with a key held across screens, and a save
  round trip (write, reload, corrupted copy).

### Fixed
- fix(lib): the DMA screen check also reads the end of the transfer. It counted a
  transfer started with the screen on outside VBlank, not one started inside VBlank
  and too big to finish there: a 0xF000-byte `dmaFillVRAM` with the screen on, called
  after `WaitForVBlank()`, lost its second pass to active display and
  `dma_unsafe_count` stayed at 0. The CPU is stopped until a general DMA is over, so
  `HVBJOY` read right after the `MDMAEN` write gives the line the transfer ended on;
  the same count and `WDM $02` follow.
- fix(build): the `dma` module declares `console`, and the module dependencies
  resolve four levels deep. A ROM listing `dma` without `console` no longer linked
  (`make test-link-modules`: 11 of 51 modules failed alone).
- fix(tools): `opensnes-rom budget` reads a section's bank from its ROM offset, not
  the CPU window. On a FastROM LoROM image past 64 banks, bank 64 (at `$C0`) was taken
  for bank 0 and showed 200 % with a false asset warning.
- fix(build): `install-luna` retries the download three times, five seconds apart,
  after a CI job failed on a network drop.
- fix(ci): the Doxygen download of the Lint and docs-deploy workflows retries five times, ten seconds apart, after the release-asset CDN answered 504 twice in a row.
- fix(build): `test-sanitizers` and `coverage-host` restore the normal compiler
  binaries when they end, so a run does not leave instrumented binaries in `bin/`.

### Changed
- perf(compiler): a division or remainder of two integer constants is
  computed by the compiler. `19391 / 3584`, `(7 * 32 + 3584 - 1) / 3584` or
  `1800 / 60` called the division helper at run time, while `7 * 32` was
  already folded. A zero divisor and the most negative value divided by -1
  (16 or 32 bits) are left to run time. Two examples change:
  `games/shard_dash` (one call gone) and `sprites/world_sprites` (six); the
  library is byte-identical. New
  fixture `const_div` (values written by hand, no helper called) and
  compiler check `const_div_fold`.
- perf(compiler): a function that calls nothing and needs more than the 16
  words of the direct-page block `tcc__lf` keeps its costliest temporaries
  there (use count weighted by loop depth) and only the rest on the stack.
  Until now one word too many sent every temporary to the stack. A 16.16
  path walk with five 32-bit locals went from 53 to 42 instructions per
  loop turn and from a 40-byte to a 10-byte stack frame. No example and no
  library function has such a function: the corpus is byte-identical. A
  function with a local whose address is taken keeps its stack frame.
  `QBE_NO_LEAF_SPLIT=1` turns it off.

## [0.54.0] — 2026-11-01

The dynamic-sprite draw is 15.8 % cheaper, `budget` reports the SPC RAM of
the heaviest module through `opensnes-music inspect`, and the sdkbench drift
lot lands. Everything below is what `[Unreleased]` held.

### Added
- perf(lib): the three dynamic-sprite draw routines (`oamDynamic8Draw`,
  `16Draw`, `32Draw`, behind `oamMetaDrawDyn` and `oamDynamicDraw`) write an
  entry's X bit 8 and size bit in one read-modify-write of the OAM high table
  (the `oammask` table now carries the clearing mask, the high-table index and
  the large-size bit), no longer round-trip the carry through `php`/`plp`, and
  look the tile up without `phx`/`plx` or three repeated size tests. The
  dynamic metasprite scene went from 55,048 to 46,360 master cycles of work a
  frame (-15.8 %) on luna. Same OAM, byte for byte: 544 bytes compared frame
  by frame against the library before, over every size mode, with X at 300,
  250, 270 and -5 so that the bit 8 path runs both ways.
- perf(lib): `oamHideRange(first, count)` parks a run of sprites in one call,
  and `oamHide()` is assembly. Measured on luna (`devtools/libbench`, rows
  `hideeach` and `hiderange`, 32 sprites): one `oamHide()` 1,790 to 800 mclk
  (-55 %; PVSnesLib's equivalent 1,443); the 32 in one `oamHideRange()` call
  57,271 to 9,824 mclk (-83 %, 307 mclk a sprite). Same bytes as the loop it
  replaces (tile, attributes and size untouched), checked against the
  definition written out in `libtests`.
- feat(lib): refusals that leave a trace. A library call that refuses its
  work answered with a code the caller was free to drop, and nothing showed
  it. Every `AUDIO_ERR_*` the audio module returns now bumps
  `audio_error_count` and stores its code in `audio_error_last`; a
  `vramQueuePush()` / `vramQueuePushSprite()` refused for want of room bumps
  `vram_queue_refused` (2 bytes of the queue's RAM). A healthy run leaves
  all three at 0; a luna test reads them from WRAM (`libtests`,
  `libtests_aram`). The cost falls on the refusal path only. Not covered:
  `dmaCopyVram()` with the screen on, which stays unchecked (the display
  state cannot be read back from the PPU and a check would charge every call).
- perf(compiler): a loop over an array of objects, measured on a reduced case
  (64 entries, a word of structure-of-arrays per field, a priority added, two
  screen tests, two words written): 64.2 to 55.2 instructions an entry and
  1,940 to 1,656 master cycles (-14.7 %) on luna. An extension that only adds
  a high half nobody reads shares the slot of what it copies, which also lets
  a value chosen by a branch keep one slot (no copy on the path past the `or`);
  a load needed on one way out of a block goes down that way
  (`sy = py[i]` read after the test on `sx`, not before it); a store to a
  direct-page slot that nothing reads again goes; a reload across an `ldx`
  goes. No source to change. `QBE_NO_COPY_SHARE`, `QBE_NO_SINK_LOAD` and
  `QBE_NO_PEEP_SLOTDEAD` turn each off.
- feat(lib): a fade that does not hold the program. `fadeOut()` and `fadeIn()`
  wait `16 x speed` frames inside the call: nothing else runs meanwhile, so
  a sound driver a game advances from its main loop is silent for the whole
  fade and catches up after it. `fadeStart(FADE_OUT | FADE_IN, speed)` writes
  the first level and returns, `fadeStep()` is called once a frame after
  `WaitForVBlank()` and returns 1 while the fade runs, 0 on the frame the
  blocking fade would have returned; `fadeRunning()` says whether one is
  under way. The same 16 levels, the same `16 x speed` frames, the same
  brightness at every frame: the two 6-frame fades of `transitions/fading`
  are non-blocking and its manifest, which pins the blocking fades' brightness
  frame by frame, still passes unchanged, with `fade_ticks` (one tick per
  frame of the fade) reading 96. 5 bytes of RAM, and the code is linked only
  if called. The blocking calls stay.
- perf(runtime): `__mul32` has a short path when both high words are 0, which
  is every `(u32)a * b` of two `u16`: its four products of the low halves
  are the whole answer, and it returns after them instead of making the six
  others (ten 8x8 hardware products in all). Measured on luna over 1,600
  products, the sum checked against the host's: two `u16`, 6,485,200 master
  cycles before and 3,148,702 after (-51 %, 4,053 to 1,968 a product); with a
  high half set, 6,485,280 and 6,649,066 (+2.5 %, 102 cycles for the test): the
  short path pays from one product in twenty. No API: C that multiplies two
  `u16` into 32 bits takes it as it is. `libtests` pins eight products
  (65535 x 65535, a zero, 256 x 256, a high half on either side, both set).
- docs(examples): the fade table of `transitions/fading` read 15, 45 and 90
  frames for speeds 1, 3 and 6; they are 16, 48 and 96.
- fix(tools): `opensnes-rom check` removes wlalink's RAM-usage markers
  (`RAM_USAGE_SLOT_*_START` / `_END`) from the `.sym` once it has read it.
  The linker writes them as bank-$00 labels whatever their bank
  (`$7E:2000` comes out as `00:2000`), so a profiler that folds PCs onto the
  nearest label credits code to them: on a game, `luna profile` put 1,177
  instructions and 39 PCs under `RAM_USAGE_SLOT_2_BANK_126_START`. The
  checks read the RAM figures from `[ramsections]` and nothing else read the
  markers; `--keep-ram-markers` leaves the file as linked. A `.sym` without
  them is not rewritten. Asked by the porting kit, which reads the profile.

### Changed
- feat(build): the starter's two tests assert `wdm_empty = true`: a
  `SNES_ASSERT` that fires (a WDM, which luna counts) fails `make test` from
  the first project on, where before only the picture and the WRAM values
  were judged. Asked by the porting kit, whose projects' manifests had never
  set it. A project that wants an assert to pass removes the line.
- feat(compiler): the label of an inlined block names the callee:
  `@inl51_userInput.3.if_false.536` where it read `@inl51.if_false.536`
  (the splice's number, the callee, the block's index in it, then the block's
  own name). A symbol map, a profile or a tool that follows a divergent write
  names the routine that was spliced in, not only its number. What makes a
  label unique leads it, so a deep chain of names cut at 80 characters
  cannot merge two blocks. The code is unchanged: the 60 ROMs of the corpus
  are byte-identical before and after, and `libbench`'s per-symbol cycles are
  the same under their new names.
- feat(examples): `games/breakout` reads at a glance. The bricks have the
  saturated colours of an arcade (silver, orange, pink, cyan, violet, green,
  red and yellow, where the teal that most rows used sank into the night
  blue), the circuit board under the playfield is a quiet texture (mostly
  its small dots) and stops at the walls, so the score panel is the
  backdrop's near-black, and the shadow under the bricks keeps 80 % of the
  board's tone, not 60 %. Drawn in `devtools/art_assets/breakout.py`; the
  tile numbering, the map's layout and the game's logic are unchanged.

## [0.53.0] — 2026-10-29

`USE_FASTROM=1` finally speeds up the code: a LoROM build addressed its C and
library code in bank $00, which reads ROM at 8 master cycles whatever MEMSEL
says, so a FastROM ROM spent the same cycles as a SlowROM one; the code is now
addressed in the $80 mirror, and the queue benchmark runs 16 % more loops.
The VRAM queue fills the VBlank to a line (`vramQueueFlushUntil`) and sends
an entry for 619 master cycles instead of 670. A link that misses a library
module names it, the asset tools are built with clang as the toolchain is,
`opensnes-sample inspect` sizes a looped sample as `encode` writes it, and
`__mul16` skips the products a zero byte makes empty. `games/breakout` gets a
steel cabinet with a channel of cyan light, a steel paddle, crisp bricks and a
ball, all drawn in the generator.

### Added
- feat(build): a link that fails on a label of the library names the
  module that holds it: `setMode is in the library module console: add
  console to LIB_MODULES`, and for a sub-module, the module that brings it
  in (`oamSet is in the library module sprite_oamset, which sprite brings
  in: add sprite to LIB_MODULES`). wlalink says only "unknown label", and
  `video.h`'s functions live in `console`, which its page did not say (it
  does now). The library's build writes the index it reads,
  `lib/build/<map>/symbols.txt` (`label module`), shipped in the release
  zip; the hint uses `sed` only.
- feat(lib): `vramQueueFlushUntil(line)` sends the queued VRAM transfers
  that end before a scanline and keeps the rest at the head of the queue,
  in order, for the next VBlank. It reads the vertical counter once, turns
  the lines left into a budget (165 bytes of `vramQueueCost()` a line) and
  finds the cut by halving over the running cost each push now notes
  (`vram_queue_cum`), so its cost does not grow with the queue
  (`VRAM_QUEUE_UNTIL_COST`, 64 bytes). Outside the vertical blank it sends
  nothing. Measured on luna with 48 entries of 128 bytes queued each frame:
  `line` 262 sends 25 a frame and the last DMA byte lands on line 261 (258
  with FastROM), 250 and 240 end on 249 and 239, PAL 312 sends all 48 by
  line 286, no byte outside the blank. Asked by a game streaming many small
  entries whose fixed budget left ten lines of each VBlank unused.
- feat(lib,build): the VRAM queue's size is the project's:
  `VRAM_QUEUE_MAX := 64` in its Makefile (1 to 255, 32 by default, 12
  bytes of the C RAM band per entry). The library is built once, so the
  queue's arrays and a capacity word the library reads are assembled per
  project (`templates/vramqueue_ram.asm`), and C is given the same number.
  A game's animated screen needs about 40 tile uploads a frame and was
  capped at 32.
- feat(lib,runtime): `nmiSetLag()` registers a callback the NMI handler runs
  on lag frames, which skip the library's VBlank work and the `nmiSet()`
  callback. Registered with both, a function runs every frame whatever the
  game's load (asked by a second game). Its stricter rules are on the
  header. While none is set, a lag frame costs one flag test.
- feat(lib): `textPrintS16()` prints a signed number, `-` first when it is
  negative. An `s16` handed to `textPrintU16()` printed -52 as `65484`.
- feat(lib): a call with a constant VRAM address the register cannot hold
  is a build error: `bgSetGfxPtr()`, `bgInitTileSet()` and
  `bgInitTileSetData()` want a multiple of 0x1000 words, `bgSetMapPtr()` a
  multiple of 0x400 (the registers keep `vramAddr >> 12` and `>> 10`, and
  tiles put at 0x0400 were read from 0x0000 without a word). The check is
  clang's, in the syntax pass every C file goes through
  (`OPENSNES_CHECK_ARGS`, `snes/types.h`); an address known only at run
  time is not checked, and the code is unchanged.
- feat(tools): a tileset larger than one 32 KB bank, written in parts, comes
  with `<name>_tiles_load(vram)` in its `.inc`, which copies every part;
  a caller that loaded `<name>_tiles` alone got the first 32 KB. mode2 and
  mode3 use it (ROMs unchanged).
- feat(tools): `opensnes-tileset convert --metatiles 16` cuts a level into
  16x16 metatiles: `<stem>.mtl` holds the distinct ones, four map entries
  each, and `<stem>.mtm` one metatile number per block, without padding;
  the `.inc` declares both and defines their count and the map's size. A
  game drew its level from a 2 KB-padded `.map` turned into a table by hand.
- feat(build,tools): the settings files of `res/<folder>/` are converted
  too, and `opensnes-rom` counts each folder of `res/` as a scene: the
  VRAM and CGRAM line gives the heaviest scene with what `res/` shares,
  where it added up every level (a game read 298 % of VRAM with five levels
  that are never loaded together). Without such folders the total says it
  is everything at once.
- feat(tools): an asset's settings file may say `vram = N` before its table,
  the bytes it holds in VRAM at once: `opensnes-rom` counts N for its scene
  instead of its files' size (0 for a sprite sheet streamed through a
  cache, the cache's size on one sheet). The tools keep the key on
  `--save`; a value outside 0..65536 is refused. A game's level with its
  sprite sheets read 237 % of VRAM for about 50 KB resident.

### Fixed
- fix(tools): `opensnes-sample inspect` sizes a looped WAV as `encode` writes
  it. It counted the whole file (1,000 samples looped from 100 to 900: 567
  bytes) where `encode --loop 100 900` writes 513, because what follows the
  loop's end is left out, and a loop that is not a whole number of 16-sample
  blocks is repeated or resampled. It now takes `--loop START END`, or the
  loop of the `.wav.toml` beside the input, and runs the encoder's own
  routine: 60 random loops gave the same bytes, loop offset and tuning as
  `encode`. Its JSON for a WAV gains `loops`, `loop_offset` and
  `tuning_x4096`.
- docs(lib): `audio.h` gave the samples' room with an echo as 58,112 bytes
  (delay 2) and 47,872 (delay 7); the code and a ROM give 58,368 and 48,128
  (`$FF00` minus 2 KB a unit of delay, minus `$0B00`). Reported by a
  project's own audio budget.
- fix(tools): the `opensnes-*` tools are built with clang, as the
  toolchain is: `CC ?= clang` in `tools/tool.mk` never applied, because
  make defines `CC` before reading a Makefile, so they were built with the
  host's `cc` (gcc on Linux), which warned on a clang pragma of
  `cute_tiled.h` at every build. `CC=...` on the command line or in the
  environment still wins.
- fix(runtime): `USE_FASTROM=1` speeds up the C code and the library, not
  only the startup and the NMI entry. A LoROM build addressed its code in
  bank $00, which reads ROM at 8 master cycles a byte whatever MEMSEL says:
  a FastROM ROM spent the same cycles as a SlowROM one (21,441,818 against
  21,441,786 over 60 frames of a queue benchmark). LoROM code is now
  addressed in the $80-$BF mirror (`memmap.inc`, `hdr.asm`), where FastROM
  applies; a SlowROM build reads it at the same speed as before, and every
  example renders the same frames. With FastROM the benchmark runs 16 %
  more loops, the VRAM queue's flush costs 560 master cycles an entry
  instead of 670. Super FX and SA-1 builds keep their mapping (on a Super
  FX cartridge $80-$BF:8000 is a second CPU ROM). The reset and NMI vectors
  enter in bank $00 and jump to the mirror at once, FastROM or not
  (`NmiEntry`, 4 bytes and 4 cycles a frame), so the program counter is
  the address of the labels a profile folds it onto. A 24-bit pointer to
  ROM in a LoROM build carries the bank byte $80 + n.
- ci: the Linux and macOS steps that build the release through `tee` fail
  when `make` fails (`set -o pipefail`, as the Windows steps already had);
  the macOS zip went missing on 2026-10-25 and only the smoke test after it
  said so.
- fix(build): `make clean` of the SDK cleans the examples again: it empties
  `lib/build` first, and the `LIB_MODULES` check stopped each example's clean
  there, so their objects and ROMs stayed. The check is skipped on `clean`.
- fix(tools): `opensnes-rom check` follows the callbacks given to
  `nmiSetLag()` when it looks for a WRAM data port write reachable from the
  NMI, as it does for `nmiSet()`'s; it let one through.
- fix(build): an asset is converted again when its `opensnes-*` tool is
  newer than its stamp. After an SDK update, a project kept the `.inc` the
  old tool wrote until `make clean`, and a C file calling what the new one
  declares did not compile.

### Changed
- feat(examples): `games/breakout`'s paddle, bricks and ball are redrawn
  crisp, pixel by pixel in `devtools/art_assets/breakout.py`. The paddle is a
  steel capsule: a one-colour outline, the light from above down the body, a
  channel of cyan light along it and a magenta diode at each end, like the
  cabinet's. A brick has an outline and a shade in its dark colour, a bevel
  on its top and left, a glint and a body (the generated brick, a soft diagonal
  glint on three tones with no outline, read blurred, and is gone with its
  file `assets/neo-lumen/ui/brick.png`); the ball has an edge and a light from
  its top left instead of a concentric halo. The sprites' palette gains three
  steel tones and a shadow tone. The paddle's shadow follows its silhouette in
  a colour close to the board's, and its right end is the left one flipped: the
  right sprite of the shadow used the left tile unflipped, which left a square
  step.
- feat(examples): `games/breakout`'s cabinet is steel with a channel of cyan
  light. The top beam and the sides were a thin magenta line and a speaker
  grille whose lit pixels were scattered and jagged at the bottom of the
  screen; they are now a dark steel beam and wall with a cyan light channel
  and a bracket every 16 pixels, drawn pixel by pixel in
  `devtools/art_assets/breakout.py` (no picture of an existing game was
  used). The tile numbering and the playfield are unchanged.
- perf(runtime): `__mul16` (a 16-bit multiply the compiler cannot turn
  into shifts) skips each partial product whose high byte is 0, so a
  multiplier or multiplicand under 256 costs one or two hardware multiplies
  instead of three: a loop of 6,400 products of mixed operands, 6,861,072
  master cycles in the routine before, 5,132,050 after (-25 %), the same
  sum.
- perf(lib): the VRAM queue's flush runs its loop with A 8-bit and X/Y
  16-bit, the word registers through Y: 619 master cycles an entry beyond
  its bytes instead of 670 (SlowROM; 560 with FastROM), libbench `vramq`
  10,854 -> 10,576. `VRAM_QUEUE_ENTRY_COST` follows the measure: 80 instead
  of 96, so `vramQueueCost()` reads 16 bytes less per entry.
- build: `make clean-all` removes everything the tree regenerates (the
  benchmarks' builds, the fuzz corpus, the release zips, the generated docs,
  the tests' temporary files); the WLA-DX clean leaves its submodule as
  checked out (43 MB of CMake output stayed); `bin/` holds hard links to the
  tools and the toolchain instead of second copies.
- build(release): the binaries of the release zip carry no debug
  information (`strip -S`): the Linux arm64 zip went from 30.6 MB to 8.4 MB
  (76.6 MB to 22.1 MB extracted). The tools behave the same; a source build
  of the SDK keeps `-g`. On macOS the `.dSYM` folders clang writes beside a
  program are left out of the zip too.
- perf(compiler): a 32-bit add, sub, and, or, xor or copy may put its result
  in its operand's slot, so a u32 value a loop carries stays in place: a
  16.16 path loop with four u32 values lost the 16 copies it made at the end
  of every iteration, 83 instructions down to 62 (a second game's case).
  A `& 0x00FFFFFF` no longer emits `and #$FFFF` on the low word. Twelve
  examples' ROMs change; every one shows the same frames.
- perf(compiler): a u32 read from a table goes straight to the add that
  uses it, without a stop in a stack slot, and `tab[i]` with a u16 `i` no
  longer writes the high word of the widened index: the same loop, 62 to
  48 instructions. Eighteen examples' ROMs change, with the same frames.
- docs(lib): the `oamSet()` and `oamSetFast()` notes no longer cite the
  "framesize=158" cost of a version long gone.
- feat(compiler): an integer constant above `$FFFF` cast to a plain pointer
  is refused (`(u8 *)0x708040`): such a pointer kept its bank only at a
  constant index, and `p[i]` read and wrote bank $00 without a word. The
  message names the fix, a `FAR` or `const` pointee; casts to those, to an
  address of bank $00's range and to a function pointer compile as before.
  The code the compiler emits does not change.

## [0.52.0] — 2026-10-24

The examples are ours. Every picture, sprite, tile, sample and module they
carry was made for OpenSNES, except four effects from Kenney's packs, and
all of it is CC0: the PVSnesLib art (Mario, Goomba,
Koopa and the rest), its songs and krom's cello sample are gone. They are set in
Daveo, a city at night where Kit the fox runs courier, drawn with PixelLab
where it holds up at the SNES's sizes and by script where it does not
(`assets/neo-lumen/README.md` lists both, with seeds and reasons). The
corpus goes from 85 examples to 60 by merging the ones that taught the same
thing twice; five diagnostic ROMs become test fixtures. Three fixes in the
library and the level converter, and a pre-push check that builds every
example from the pushed commit alone.

### Added
- feat(examples): **the Néo-Lumen art** in `assets/neo-lumen/` (characters,
  backgrounds, tiles, props, UI, the logo), CC0, generated with PixelLab and
  edited by hand where noted; `devtools/art_assets/` (`make art-assets`)
  converts it into the examples' tilesets, maps and palettes, with
  `--check` to prove the committed files are what it writes.
- feat(examples): **our own sound** — `devtools/audio_assets/`
  (`make audio-assets`) composes the tracker modules ("Daveo Nocturne",
  "Daveo Rooftops", an arrangement of Korobeiniki, the large-bank
  fixture's long nocturne) and synthesizes their instruments and the cello
  of `apu_switch` and `soundboard`; the effects are Kenney's CC0 packs.
- feat(examples): `games/rooftop_run` is a complete game (title to game
  over) on the rooftops; `games/breakout` is Neon Breaker, the bar's arcade
  cabinet; `mode7/mode7_racing` a hover-bike race round a lagoon;
  `audio/speech_synth` says "OPEN SNES... DAVEO" with five new phonemes and
  a pause in its sequencer.
- feat(devtools): `make check-clean-export`, also run by the pre-push hook
  (`make hooks`): every example is built from a `git archive` of the pushed
  commit, after a `make clean`, so a file the commit leaves out (one that
  `.gitignore` hides, say) fails before the push instead of on every CI leg.

### Changed
- refactor(examples): **85 examples become 60.** Merged into the example
  that teaches the same thing: `mosaic` into `fading`, `transparent_window`
  into `window`, `snesmod_sfx` into `snesmod_music`, `echo` into
  `soundboard`, `pitch_mod` and `play_noise` into `apu_switch`,
  `hdma_indirect_gradient` into `gradient_colors`, `mode1_lz77` into
  `mode1`, `mode4` into `mode2`, `pseudo_hires` into `transparency`,
  `timer` and `two_players` into `controller`, `fix32_orbit` into
  `aim_target`, `scroll_message` into `mixed_scroll`, `dynamic_metasprite`
  into `dynamic_sprite`, `mode1_bg3_priority` into `panel_hud`,
  `slope_collision` into `platform_objects`, `dsp1_cube` into
  `dsp1_ground`. `maps/dynamic_map` is removed. `mode6`, `sa1_hello`, `sa1_save`, `superfx_hello` and
  `superfx_save` move to `testing/fixtures/retired_examples/`, still built
  for the tests and the hardware protocol.
- refactor(examples): **renamed and moved** — `games/` keeps the two
  complete games: `games/tetris` is `games/blocks` (a trademark),
  `games/likemario` is `games/rooftop_run`, `games/breakout` stays;
  `games/mapandobjects` is `demos/platform_objects`, `games/shmup_1942` is
  `demos/shmup`, `games/rpg` is `demos/rpg`, `games/mode7_racing` is
  `mode7/mode7_racing`, and `games/mode7_flying` merges into
  `mode7/rotate_scale`.
- refactor(examples): every remaining example is redrawn in the city, with
  its README and screenshot: Kit walks, scrolls, collides and saves; the
  windows are a torch beam and a tram's portholes; the Mode 7 examples fly
  over its streets and canals; the terminals of its back street boot,
  print and save.
- chore(testing): luna pinned to v1.40.0.
- docs(lib): the comments of `anim.h`, `map.h`, `object.h`, `panel.h` and
  `sprite.h` use the new example names; `dsp1.h` states the signs of
  `dsp1Project()` and `dsp1Target()` as measured (H right-positive, V
  down-positive).
- docs(readme): a new logo, Kit over an OPENSNES wordmark.

### Fixed
- fix(examples): `perspective_rotate` turns one 7.5-degree step every four
  frames, as its README says, instead of one a frame.
- fix(lib): `hdmaColorGradient()`, `hdmaIrisWipe()` and `hdmaBrightnessGradient()`
  set their channel up again when it is enabled for something else. Since 0.48
  they only moved the table pointer whenever the channel was enabled, so a
  channel left running another table (hdma_helpers keeps channel 6 on BG1HOFS
  between effects) received the effect's table in the wrong register and mode:
  the colour gradient and the iris drew nothing. They now read the channel's
  DMAP and BBAD, which are readable (anomie-regs), and move only the table when
  the channel already runs that effect. `dma_hdma_helpers_gradient` and
  `dma_hdma_helpers_iris` hash the drawn frame; both fail without the fix.
- fix(tools): `opensnes-level convert --quadrant` writes VRAM tiles. The
  `.q16` took each cell's Tiled tile id as its VRAM tile, which holds only
  while the tileset converter's table is the identity; once it has merged
  duplicate tiles, or the tileset is wider than 16 tiles (its map is written
  in rows of 32), the map named the wrong tiles. The quadrant map now goes
  through the table, as the `.t16` and the `map` module do, with the
  converter's flips and palette bank and Tiled's flips on top. A golden case
  permutes the table; it fails without the fix.
- fix(tools): `opensnes-level` reads an integer property right when it is the
  last of the last object of a map. The Tiled parser (cute_tiled) told an
  int from a float by looking for a `.` up to the next `,`; after the map's
  last object there is none when `layers` is the last key, so it read past
  the end of the buffer, and the value came out right or as 0 from one run
  to the next (a heap-buffer-overflow under ASan). The scan now stops at the
  number's end. A golden case runs that map; under `make test-sanitizers`
  it fails without the fix.

## [0.51.0] — 2026-10-18

The silent defects found by the 1.0 audit, fixed: a variable-length array
is refused instead of compiled into a frame too small, a struct copied from
a named const object reads its bank, the NMI's DMAs move to channel 7 and
leave the HDMA channels alone, the HDMAs to INIDISP take the form two
console errata ask for, an SA-1 ROM whose boot left bank $00 and a
soundbank too big for the SPC700's RAM are refused, a ROM the post-link
check refuses is deleted. The SNESMOD driver is built from its source. The
compiler keeps a loop's pointers and indexes in place (the SDK bench at
62 % faster than PVSnesLib), the eight earlier converters are retired for
the `opensnes-*` tools, `opensnes init --template game` is the starter,
and the documentation says what the code does.

### Added
- feat(lib): **`vramQueueCost()`** — what the VRAM queue already holds
  will cost the VBlank, in bytes: each entry's size plus
  `VRAM_QUEUE_ENTRY_COST` (96, the flush's per-entry overhead). Kept by
  `vramQueuePush()` / `vramQueuePushSprite()`, set to 0 by the flush,
  saturated at `$FFFF`. A module that streams sprite frames after others
  have queued their own uploads can budget what is left without walking
  the queue's arrays. Asked by a game built on the SDK.
- feat(lib): **`audioReleaseEcho()`** turns the echo off and gives its ring
  back to the samples: the sample area reaches `$FFC0` again, and samples
  may be loaded where the ring was as soon as it returns (the driver
  answers once the S-DSP has stopped writing there). Until now a ring, once
  configured, stayed taken: `audioDisableEcho()` keeps it so that
  `audioEnableEcho()` can bring the same echo back. Asked by a game built
  on the SDK.
- feat(lib): **a sample loaded while the game runs** —
  `audioLoadSampleBegin(id, brrData, size, loopPoint)` takes the place in
  the sound CPU's memory and sends nothing, `audioLoadSampleStep(maxBytes)`
  sends a piece and returns what is left (0: playable; `AUDIO_LOAD_FAILED`
  if the driver stopped answering). `audioLoadSample()` does not return
  before the whole sample is sent, ten frames of a stopped game for 5.6 KB;
  between two steps the driver is in its command loop, so playing voices go
  on and voice commands pass. One sample at a time; other
  `audioLoadSample()` calls stay allowed and go above the place taken;
  `audioUnloadSample()` on the slot gives the load up. A step of 64 costs
  about 59,750 master cycles (18,700 fixed, 650 a byte), 17 % of a frame.
  Asked by a game built on the SDK.
- feat(lib): **`audioSetVoiceVolumePitch(voice, volume, pitch)`** and
  `audioSetVoicePan(voice, pan)`: the volume and the pitch of a voice in one
  command to the driver (`VSET`, opcode `$10`), the volume split between
  left and right by the voice's pan — the one `audioPlaySampleOn()` gave it
  or `audioSetVoicePan()` set since, with the same formula, so a voice hard
  left stays hard left; the driver learns a pan (`VPAN`, `$11`) only when it
  changes. A sequencer in tremolo and vibrato sent `audioSetVoiceVolume()`
  then `audioSetVoicePitch()` at every tick, two handshakes: four voices
  updated every frame cost 10 621 master cycles a voice, 5 500 with the one
  call (−48 %, luna), the DSP left in the same state. The call is assembly
  (`audio_vset.asm`): in C it cost more than the handshake it saved.
  Driver protocol version 2. Pinned by the libtests and by fourteen register
  assertions of manifest `audio_v2` (left, right, a pan in between, the
  centre by default, the clamps).
- feat(bench): `stepseq`, the 24th workload of `make bench-sdk`, measured for
  OpenSNES alone: a four-channel step sequencer ticked 2 000 times — parallel
  `u16` arrays indexed by the channel, a `switch` on an opcode byte, `s8`
  effect tables read at `e + 5 + k`, a 32-bit division at each period change
  — the shape of a sound interpreter. 65,378,506 master
  cycles, 8 172 a channel-tick (the criterion is 5 000). PVSnesLib's compiler
  leaves another checksum (0x5078 for the 0x7552 of the native build and of
  ours), so the runner prints the row "ours only" and keeps it out of the
  totals (`OPENSNES_ONLY` in `run.py`).

### Performance
- perf(compiler): **a pointer walked by a loop stays in place for the whole
  loop.** A loop that reads through a far pointer and steps it, such as
  `for (; n; n--, q += stride) ... q[0] ... q[1] ...`, loaded the pointer
  again at the top of every turn. It is now loaded once before the loop and
  stepped where it lies: four instructions a turn fewer. When the pointer is
  read after the loop, it is written back on the way out.
- perf(compiler): **`a[i + 8]` next to `a[i]` reuses its index when i is
  bounded.** When i is a byte or masked by a constant, `(i + 8) * 2` is
  `i * 2 + 16` exactly, and the second access reads `a+16,x` on the X the
  first one loaded, instead of computing the index again. An unbounded
  16-bit index is left as it is, since `i + 8` may wrap: the compiler does
  not assume an access stays inside its array. A member of a union
  (`u.w[k + 8]`) is folded the same way.
- perf(compiler): **counted loops lose their copies and their jump back.**
  A step computed into temporaries then copied (`q += stride` on a far
  pointer) is stored into the variable at once; a value stored and read
  back before the step's label is not; and a loop whose count is tested at
  its top tests it at its end (`dec n / bne @body` instead of a jump back
  to the test).
- perf(compiler): **a pointer read several times in a row is set up once.**
  `q[0]`, `q[1]`, `q[2]` read through one pointer, with another array's
  index computed between them, set the pointer up again before each read;
  and `(d & m) | q[1]` ORs `q[1]` straight from memory.
- perf(compiler): **a function holding a variable shift keeps its peephole
  optimisations.** The shift's loop has an anonymous label, which made the
  liveness of the peephole stage give up on the whole function: dead
  stores stayed and no indexed load was fused into its operation.
- perf(compiler): **`d[k] |= p[k]` from ROM into far RAM: 5 instructions a
  word, 4 through a pointer, instead of 9 and 10.** An indexed load stays the
  operand of the operation it feeds when the other operand is indexed by
  another slot (X is set back before the operation) or read through a
  pointer, and a 16-bit and, or or xor no longer makes the next word stage
  that pointer again.
- perf(compiler): **X is known across the blocks of a function, and an
  indexed load is the operand of what it feeds.** Two text rules of the
  emitter's peephole stage. A function that indexes parallel arrays by one
  value — a channel, an entity — scaled it and put it in X at the
  top of every block (`lda 2,s / tax`, seven cycles each time): a forward
  analysis of what A and X hold now carries that knowledge across labels.
  And `lda SYM,x / sta T / lda Y / cmp T` is `lda Y / cmp SYM,x` (also adc,
  sbc, and, ora, eor), 17 cycles to 9. SDK bench: `physics` −26.5 %, `sort`
  −14.6 %, `dist` −8.2 %, `collide` −5.4 %, `place` −3.8 %, `depot` −3.4 %,
  the total −2.0 % (−61.4 % against PVSnesLib), 181 bytes smaller; the
  sequencer workload 7 951 → 7 295 master cycles a channel-tick (−8.2 %).
  `QBE_NO_PEEP_XFLOW=1` and `QBE_NO_PEEP_FUSE=1` switch each off.
- perf(runtime): the 32-by-16 division of the runtime (`div32_ucore`, the
  path `u32 / u16` takes) runs its sixteen low steps unrolled, the quotient
  bit rolled in from the carry instead of an `inc` in memory: 1 167 → 946
  master cycles a division on the sequencer workload (−19 %). 190 bytes
  more in a ROM that divides 32 bits.

### Changed
- feat(tools): **`opensnes init --template game` is the SDK's starter.** It
  copies `starter/`: `main.c`, `res/player.png` with the settings file the
  build converts it from, `.gitignore` and two luna tests, the ROM they
  name renamed after the project. A new project shows the one thing every
  asset needs, a settings file beside it.
- feat(tools): **`opensnes-sprite sheet --pack` is removed**, and `pack =
  true` in a `[sheet]` table is refused. Packed pixels are the Mode 7
  background format, which sprites cannot read; `opensnes-tileset convert
  --pack` (and `--mode 7`) keeps it. `docs/UPGRADING.md` lists it.
- build(release): **the zip ships the library's objects without the
  compiler's intermediate `.asm`** (538 files to 348), and
  `templates/gsu_boot.sfx`, which nothing used, is gone.
  `docs/tools/README.md` says what is in `bin/`.
- chore(testing): **luna is pinned to v1.39.0**, with no reference moved.
- docs: **the documentation is brought back in line with the code.** A
  review of every user page and of the commits since 0.50.0 found about 160
  claims that no longer held; the ones a reader would follow and fail on
  (`luna frames --out`, a `.wav` converted with no settings file, removed
  names in the PVSnesLib guide, an HDMA mask that took the DMA helpers'
  channel, a settings example the tool refuses, `colorMathDisable(layers)`)
  are fixed, with the channel 7 guidance, the INIDISP HDMA form, the
  retired converters' names and the stale figures across the tutorials,
  the headers' comments, the examples' READMEs and the site's front page.
  The SDK benchmark is measured again: 62 % faster than PVSnesLib on 23
  workloads.
- build(lib): **the SNESMOD driver is built from its source.**
  `lib/source/sm_spc.asm` held the SPC700 driver as 5 522 bytes of
  `.byte` lines, patched in place for the stop and pause fix; its source,
  Mukunda Johnson's driver in the WLA-DX syntax PVSnesLib converted it to,
  is now `lib/source/sm_spc.spc700.asm`, assembled by `wla-spc700` at
  every library build like the audio engine's driver, with the stop and
  pause fix written in it. The bytes are the same: every example ROM is
  identical. `opensnes-music` takes its copy from the same build.
- chore(tools): **cmdparser is gone.** The vendored option parser (Apache
  2.0) came with PVSnesLib's gfx4snes; no tool has compiled it since the
  `opensnes-*` tools replaced gfx4snes and img2snes, yet the release still
  shipped its licence. Its sources, its licence and the copy in the release
  recipe are removed.
- docs(examples): **the examples reviewed before 1.0; 85 of them.** Six
  taught the opposite of the SDK or the hardware and are corrected
  (an HDMA window table that "must be refreshed every scanline", two
  Mode 7 games reading a const table through assembly because C "cannot",
  a tilemap buffer reached through assembly instead of `FAR`, a Mode 7
  perspective re-arming HDMA during the display, Mode 3's second layer
  called 4-colour); the retired converters, dated history and internal
  jargon are gone from the example pages; fifteen examples now start with
  `consoleInit()`; breakout and tetris read the joypad through
  `padHeld()` / `padPressed()`; likemario streams its map column through
  `vramqueue`. Three examples that repeated another left the corpus and
  became test fixtures: `maps/tiled` (its Tiled walkthrough is now in
  `maps/map_scroll`), `sprites/metasprite` (see `sprites/sprite_sizes` and
  `sprites/aseprite_pipeline`) and `audio/snesmod_music_large`.
- build(tools): **the eight earlier converters are retired.** `gfx4snes`,
  `smconv`, `wav2brr`, `tmx2snes`, `aseprite2snes`, `font2snes`, `img2snes`
  and `palplan` each did what an `opensnes-*` tool now does with the same
  code, to the same bytes (every new tool's golden suite compares against
  the old one's goldens; smconv's compressed-sample cases now run through
  `opensnes-music`). Their binaries are no longer built or shipped; their
  converter sources and goldens moved to `tools/lib/`, linked into the tools
  that replaced them, so `tools/` lists only the shipped tools. SNESMOD
  music (`SOUNDBANK_SRC`) is converted by `opensnes-music`, to identical
  soundbanks and ROMs in the six examples that use it. `GFXSRC` (no example
  or known project used it) stops the build with a message naming the
  settings file that replaces it; the `.wav` -> `.brr` rule is gone (a
  `.wav.toml` replaces it). `docs/UPGRADING.md` and `docs/tools/legacy.md`
  say what to change.
- feat(lib): **the echo ring takes what its delay needs.** It started at
  `$C000` whatever the delay: the first `audioSetEcho()` took 16 KB off the
  sample area for a ring of 2 KB per unit of delay, and a game with more
  than 46 KB of samples could have no echo at all. The ring is now the top
  delay x 2 KB under `$FF00` (`ESA = $FF - 8 x delay`): 58,112 bytes of
  samples with a delay of 2, 47,872 with 7. `audioSetEcho()` still answers
  `AUDIO_ERR_NO_MEMORY`, nothing changed, when samples already loaded are
  in the ring's way; a shorter delay than the last gives memory back.
  **`audioSetEcho()` blocks longer**: the S-DSP takes a new delay only when
  the ring it runs reaches its end (snesdev wiki, Errata), and a longer old
  ring from the new start would pass `$FFFF` and write over the driver, so
  the driver keeps the ring's writes off for that time — up to 240 ms on
  the first call, 16 ms per unit of the previous delay after. Call it at
  scene setup. Asked by a game built on the SDK.

### Fixed
- fix(tools): **the `.spc` of `opensnes-music spc` runs the driver games
  run.** The tool carried its own copy of the SNESMOD driver (5 546 bytes,
  an older build from PVSnesLib's smconv), different from the library's
  (5 522 bytes, with the stop and pause fix): 4 854 bytes differed. The
  tool now takes the library's driver at compile time, and its golden
  checks that the `.spc` holds that driver.
- fix(tools): **`opensnes-music` puts the module where the driver reads it,
  and refuses one the SPC700's RAM cannot hold.** `opensnes-music spc` wrote
  the module at `$19AA` while the driver reads it at `$1A00`: the preview
  `.spc` held `$FF` where the song should start. `opensnes-music bank` only
  warned about a module too big for the SPC700's RAM, then wrote the
  soundbank and exited 0; it now refuses it (exit 1, nothing written), and
  so does `spc`. The limit is the driver's: the module and its BRR samples
  from `$1A00` up to the echo buffer, which sits under `$FF00` and takes
  2 KB per step of echo delay (58 368 bytes without echo). The figure
  `inspect` and `--json` print (`spc_ram_bytes`, `spc_ram_free`) is that
  one: for `pollen8.it`, 16 446 bytes of 29 952, where it said 44 137 of
  57 957 — the old figure counted the echo as data and the instruments as
  nothing. The soundbank itself is unchanged, byte for byte.
- fix(tools,docs): **an SA-1 ROM whose `SA1Start` left bank $00 is refused.**
  The SA-1 reset vector is 16-bit, so the SA-1 starts only in the ROM of
  bank $00. The SA-1 tutorial taught a boot section in `SUPERFREE`, which
  the linker moves to bank $01 once bank $00 fills: the build was green and
  the SA-1 never ran. `opensnes-rom check` now refuses the ROM and names
  the directive; the tutorial uses the template's `BANK 0 SLOT "ROM"
  SEMIFREE` and enables BW-RAM writes (CBWE) as the template does.
- fix(lib): **the HDMAs to INIDISP take the form two console errata ask
  for.** `gsuSetupHdmaBlanking()` and `hdmaBrightnessGradient()` wrote
  INIDISP with a one-register HDMA (B-bus address `$00`), which on an
  S-CPU-A console can make a general DMA fail with no trace — and the Super
  FX presentation runs its DMAs in those bands; and the letterbox blanked
  with `$80`, which a 1-CHIP console fades in over 72 pixels or more at
  each band's end. Both now write `$21FF` then `$2100` (transfer mode 1,
  each value twice) and blank with `$8F` (snesdev-wiki Errata; undisbeliever).
  luna models no console revision, so the change is in the tables and the
  registers, asserted by the Super FX fixture; the console session will
  see the rest. `hdmaBrightnessGradient()` takes 56 more bytes of RAM (169).
- fix(compiler): **a struct copied from a named `const` object reads its
  bank.** `r = kl;`, with `kl` a `static const` struct in an asset bank,
  was copied with bank-$00 loads, where `s = kl.k` read the right bank;
  an element of a const array of structs, a const union and a local
  initialised from a const object did the same. The link check refused
  those ROMs ("C code reads bank $01+ data with bank-$00 addressing"),
  so nothing wrong shipped. The copy now carries the access flags of both
  sides (`const` and `FAR` far, `volatile` kept). Pinned by the compiler
  check `copy_from_named_const`.
- fix(lib,runtime): **the NMI's DMAs leave the HDMA channels alone.** The
  text flush ran on channel 1 and the dynamic sprite uploads on channels
  1 to 4, so a Super FX letterbox (`gsuSetupHdmaBlanking`, HDMA channel 1)
  with text on screen stayed black — the next frame read the text buffer as
  its table — and the game's own HDMA on channels 2 to 4 was overwritten by
  any dynamic sprite upload. Every DMA of the NMI now runs on channel 7,
  after the OAM transfer's; `textInit()`'s immediate flush uses channel 0,
  the DMA helpers'. Channels 1 to 6 are free for HDMA (`hdma.h`). Pinned by
  the fixture `libtests_dma_channels`, which reads the channels' registers
  back after forty frames of letterbox, HDMA, text and 32x32 uploads.
- fix(build): **a ROM the post-link check refuses does not survive.** The
  linker writes the `.sfc` before `opensnes-rom check` reads it, so a ROM
  the check refused stayed on disk and the next `make`, finding it newer
  than its objects, said "Built" and exited 0. `make/common.mk` now sets
  `.DELETE_ON_ERROR:`; the failed target is deleted and every later `make`
  links and fails again. Pinned by `make test-project`.
- fix(compiler): **a variable-length array is refused.** `u16 a[n];` with
  `n` known at run time — or a `const` variable, which is not a constant
  expression in C — compiled without a word: the backend gave the array a
  fixed 2-byte frame slot, and a function filling it wrote over its own
  return address. cproc now stops with "variable-length arrays are not
  supported on w65816", the driver
  defines `__STDC_NO_VLA__`, and QBE refuses a run-time-sized alloc from
  any front end. Use an `enum` or a `#define` for the length. No example or
  library source changed. Pinned by `cases/negative/vla*.c`.
- fix(tools): **an output `opensnes-music bank` cannot open is an error.**
  When the `.asm` or `.h` could not be opened the tool wrote through a null
  pointer and crashed; when the `.bnk` could not, it wrote nothing and
  exited 0. It now says "cannot write the soundbank" and exits 3. The
  converters behind `opensnes-music`, `opensnes-image` and
  `opensnes-palette` also stop with "out of memory" (exit 3) on a failed
  allocation instead of writing through a null pointer.
- fix(tools): **`opensnes-level` refuses a tile layer whose name is not a
  plain file name.** The name comes from the map and names the output file;
  a layer called `../escape/PWN` wrote outside `--out`, and a name of 1000
  characters overflowed the path buffer. A name is now 1 to 64 characters
  with no `/`, `\`, `:` or `..`, and the paths are built bounded. The maps
  of the examples (`BG1`, `Entities`) are unchanged.
- fix(tools): **the `opensnes` CLI runs make and the SDK's tools without a
  shell.** `build`, `test`, `run`, `budget`, `release` and `doctor` passed
  paths to `system()` / `popen()` inside double quotes, so a project folder
  named `p$(touch x)` ran `touch`, and a folder holding a quote broke the
  build. They now start programs with an argument list (`fork` + `execvp`;
  `_spawnvp` with each argument quoted on Windows).
- fix(compiler): **a loop counter whose address is taken keeps its value.**
  `for (i = 0; i < 3; i++)` with `&i` taken somewhere left `i` at 0: the
  rule that keeps a loop counter in X moved the increment to X and left the
  second store of the step, to the counter's home on the stack, storing a
  stale value. The rule now leaves such a loop alone. Found by the
  statement differential test.
- fix(tools): **`opensnes-tileset --rearrange` keeps an opaque black
  opaque.** Before regrouping the colours into banks, it folded every index
  onto the first index of the same colour, index 0 among them: a pixel of
  index 5 whose colour equalled index 0's (black, or anything black on five
  bits) came out as 0, transparent. Index 0 is transparent by its place,
  not by its colour; it is no longer a target of that folding. Found by a
  game built on the SDK.
- fix(compiler): **a const table of more than 16,384 elements compiles.**
  QBE's emitter buffered the items of an initialized object in a fixed table
  of 16,384 and died on the next with "too many data items", naming nothing
  (found by a game built on the SDK). The buffer
  grows. What bounds an object is the ROM bank — a section cannot span one —
  and wlalink now says so: its no-room refusal names the object (the
  section's first label), its size and the bank's (`KNOWN_LIMITATIONS.md`).
  No ROM of the corpus changes (88/88 byte-identical).
- fix(release): **the SDK zip installs luna again.** `scripts/install-luna.sh`
  checks the archive it downloads against `testing/luna.sha256`, and the zip
  shipped `luna.version` without it: in a freshly unzipped SDK, the installer
  every page and message points to stopped with "no SHA-256" (every zip up
  to v0.50.0). The release recipe copies the sums, and `release-smoke` fails
  on a zip without them or without a sum for each of the four archives.
- fix(tools): **`opensnes-tileset convert --blank`** (and `gfx4snes -b`) on a
  picture whose first block is blank wrote the added blank tile **and** the
  picture's own, while the map numbered the tiles as if there were one: every
  cell showed the tile before its own. The blank tile is now written only
  when the picture does not start with one (the map counts from 1 then, from
  0 otherwise), so the `.pic` and the `.map` always agree. In Modes 5 and 6,
  where a map entry names two tiles side by side, the option wrote one blank
  tile and counted two: every cell but the first was one tile off; two are
  written. Found by a game built on the SDK. No example used the option.
- fix(lib): an echo configured without `audioSetEchoFilter()` was silent:
  the filter's eight taps were the zeros a reset leaves. The driver starts
  with tap 0 at 127, the filter that passes the echo through; the call is
  optional.
- fix(lib): `audioEnableEcho()` after `audioDisableEcho()` gave no echo:
  the driver set the voice mask and left the echo volumes at 0 and the
  ring's writes off, so only a new `audioSetEcho()` brought the echo back
  (`examples/audio/echo` showed its "wet" colour over a dry sound after two
  presses of START). The driver now starts the ring again as
  `audioSetEcho()` configured it, cleared. `examples/audio/soundboard`
  configures its hall once and toggles it with the two calls.

## [0.50.0] — 2026-10-12

A primitive for text
composed at the pixel (`tileBlitGlyph2bpp()`, with the example that teaches
it), the compiler's stage 2 (a counted loop runs on its byte offset, kept in
X: `farClear` 291 → 126 master cycles a word over the two lots), the
hardware multiply and divide helpers waiting the cycles the unit needs and
no more (judged by luna, which models the unit since its `64c771d`), the
workload `farfill` at the SDK bench. Four examples off HDMA
channel 0, the NMI's text flush by dirty range, `oamDrawMetasprite` in
assembly.


### Added
- feat(bench): `farfill`, the 23rd workload of `make bench-sdk`: a screen of
  96 glyphs and 24 bars composed at the pixel into a far 2bpp layer, four
  times, then the same on a near buffer (`farClear` is the
  bare `for` over an index, the line the compiler's stage 2 is measured
  on). PVSnesLib 134,854,318 master cycles, OpenSNES 56,639,980 (−58.0 %),
  both leaving the same checksum; the two SDKs' totals become 325.9 M and
  129.6 M (−60.2 %).
- feat(lib): **`tileBlitGlyph2bpp()`** (`snes/tile.h`, module `tile`): ORs
  rows of a 2bpp glyph into a tile and the tile to its right at a pixel shift
  of 0 to 7 — the primitive of text composed at the pixel in a 2bpp layer
  (a proportional font, a label at any x and y). Two calls cover the four
  tiles a glyph placed at (x, y) can touch. Assembly, far pointers, a
  jump into a chain of `lsr` for the shift, reentrant. About 12 000
  master cycles a glyph for the two calls on luna. Pinned by the libtests (32 cases against a C
  reference in the ROM, one case pinned from outside).
- feat(examples): `text/pixel_text` — four lines of a 5x7 font at a 6-pixel
  pitch, none on the tile grid, composed in a FAR layer and sent to VRAM in
  two halves; A shifts every line one pixel. No assets: the font is bits,
  the glyphs are built at boot. Manifest `text_pixel_text` (a checksum of the
  layer before and after the press). The 88th example.
- feat(examples): **`sprites/world_sprites`** — the example `oamPlaceWorld()`
  did not have: 17 coins of 16 x 16 and six walkers of 32 x 32 in a 512 x 448
  world, a camera the D-pad scrolls, two batches (one size each, the size
  bit set once), the walkers sorted by depth every frame with the batch's
  `order` (slots permuted, arrays untouched), and `visible[]` read back.
  The 87th example; manifest `oam_world_sprites` pins the camera's clamp
  at the world's edge, the count the call reports and the walker in the
  front slot.
- bench: **a 32-bit division row in `make bench-sdk`** (`div32`: 200 steps
  of `u32 / u16`, twice a step, and a `u32 / u32` every eighth).
  Measured: PVSnesLib 11,361,754 master cycles, OpenSNES 5,124,814
  (-54.9 %); code 888 to 452 bytes. PVSnesLib's figures re-measured on the
  same tree (`fa758c9b`) for the whole table.
- feat(lib): **`OamWorldBatch.order`, for a game that sorts its sprites by
  depth**. OAM order is drawing
  order, so a game seen from above re-sorts its actors every frame; until
  now it had to keep a second copy of x, y, tile and attr in sorted order
  and refill it. With `order`, slot `first_id + i` shows sprite
  `order[i]`: the arrays stay indexed by the sprite and the sort permutes
  one byte each. `visible[]` stays indexed by the sprite; an `order` byte
  that is not under `count` hides its slot. A batch written without the
  field behaves as before (`order` is 0). Measured (`devtools/libbench`,
  new row `worldo`): 36,400 master cycles a frame for 19 sorted sprites,
  about 240 more a sprite than unsorted; the unsorted path pays one test a
  call (about 180 master cycles). `compiler/ABI.md` now says that the
  32 bytes of `tcc__lf` are scratch for a callee, which this routine uses,
  and its direct-page map is corrected against a linked `.sym`.
- build: **a project and the library rebuild their C when the compiler
  changes.** The C objects did not depend on `bin/cc65816`, `cproc-qbe`
  and `qbe`: after an SDK update, `make` in a project said "nothing to be
  done" and linked what the old compiler had produced; `make` in the SDK
  kept the library's C functions as the old compiler had made them. Both
  now keep a checksum of the three binaries in a stamp their C objects
  depend on (a first version named the binaries as prerequisites, and on
  Windows the library's C was then not built at all, without an error:
  one push of `develop` was red for it).
- build: a project's C objects also depend on the `.inc` files beside the
  sources and in their `res/` folders, not only on the `.h`: a regenerated
  `res/tables.inc` that a `.c` includes now recompiles it.
- build: the syntax check of a project's C no longer refuses an
  initializer that leaves out the last fields of a structure
  (`-Wno-missing-field-initializers`). C sets them to 0, and that is how a
  structure of the SDK gains an optional field without breaking the
  projects that already declare it: with the warning as an error, a batch
  written `{ x, y, tile, attr, seen, 0, 12, 32 }`, as the documentation
  shows it, stopped compiling when `order` arrived.

- feat(lib): **the sample area of the sound CPU reaches $FFC0 while no echo
  is configured**: 62,656 bytes instead of 46,336. The 16 KB above $C000
  were kept for the echo ring whether the game used an echo or not; they
  are the game's until its first `audioSetEcho()`, which now answers
  `AUDIO_ERR_NO_MEMORY` if samples already reach into the ring.
  `audioGetFreeMemory()` reports the limit that applies. The DSP writes
  nothing there while echo writes are off (FLG bit 5), which the driver
  sets at start.
- docs(lib): `vramQueuePush()` and `vramQueuePushSprite()` say that the
  queue keeps the pointer: the bytes are read at the flush, and a buffer
  filled again before it sends its last contents for every entry.
- feat(tools): `opensnes-sample` writes the tuning factor of a resampled
  loop in the generated header (`<name>_tuning`, x4096) and in `--json`
  (`"tuning_x4096"`); its page says what it does of a loop that is not a
  multiple of 16 samples (repeats it under 2,000 samples, resamples it
  above).

### Performance
- perf(compiler): **stage 2, T2 and T3 — a counted loop runs on its byte
  offset, kept in X.** `ivar.c` (QBE, before `gcm`) replaces a loop
  counter whose every use is the same scaled index `c·i` by that index: a
  phi initialised to `c·i0`, stepping by `c·step`, tested against `c·N`,
  when the three are constants and nothing wraps at 16 bits. Then a text
  rule of the emitter's peephole stage (`peephole_loop_x`) keeps that
  counter in X across a loop whose body has no call and does not write X:
  `ldx / cpx` on the way in, `inx` as the step, `cpx` at the bottom.
  `for (k = 0; k < 1920; k++) layer.w[k] = 0`, 10 instructions and 231
  master cycles a word before: 5 instructions, 126 a word. sdkbench total 129.57 M → 128.77 M master cycles (−0.6 %; −60.5 % against
  PVSnesLib); `copy` −17 %, `decimal` −10 %, `sieve` −7 %.
  `QBE_NO_IVAR=1` and `QBE_NO_PEEP_LOOPX=1` switch each off.
- perf(lib): **the hardware multiply and divide helpers wait the time the
  unit needs, not twice it.** The product is complete 8 CPU cycles after
  the write of `$4203`, the quotient 16 after `$4206` (anomie-regs; luna
  models it one bit per cycle since its `64c771d`, and a probe reads a
  wrong high byte at 7 and the right one at 8). `tcc_mul16` waited 14
  cycles on each of its three products, `tcc_div16` 22, `tcc_mul32`,
  `fixMul`, `fixLerp` and the `fixed32` products 13 to 15: now 10, 18 and
  11, one `nop` of margin kept over the figure. The products are also
  ordered so that two in a row share the WRMPYA operand, which the unit
  does not alter, and the second does not rewrite `$4202`. Per call:
  `tcc_mul16` −20 cycles, `tcc_mul32` −76, `fixMul` −26, `fixLerp` −13,
  `tcc_div16` −4. Judged by the library tests and the differential hunts
  run on that luna binary; the pinned 1.38.0 returns the product at once
  and cannot tell a short wait from a long one.
- perf(runtime,lib): **the NMI sends only the text that changed.** The
  tilemap flush DMAed all 2048 bytes of the text buffer at every VBlank
  that followed a write — 16,384 master cycles, above the 12,000 of the
  NMI budget, for a counter that changes one row. The text writers
  (`textPutChar`, `textPrint` and its run, `textClear`, `textClearRect`)
  now keep the range of bytes written since the last flush
  (`tilemap_dirty_lo` / `_hi`, next to `tilemap_src_addr` in `crt0.asm`),
  and the flush sends that range to the matching VRAM address.
  `textFlush()` keeps its contract for a buffer written by hand: it marks
  the whole buffer. Measured on luna, frames 60-300: `basics/timer`'s
  flush 17,650 to 3,400 master cycles a frame (its active frame -21 %),
  `input/controller`'s 17,650 to 1,350 (-40 %); the timer manifest now
  caps the VBlank DMA at 1,024 bytes a frame, which the ROM built before
  fails.
- perf(lib): **`oamDrawMetasprite` is assembly** (`lib/source/sprite_meta.asm`;
  header unchanged). It was compiled C calling `oamSet()` and
  `oamSetSize()` for every piece — the library's heaviest function in a
  profile of the whole corpus (2.6 % of its work, two examples). The loop
  now writes a piece's four bytes and two high-table bits itself, and
  keeps every rule of the C version: the frame ends at dx = -128 or at id
  128, a piece outside x -63..255 or y -63..239 is skipped without an id,
  a piece naming no palette takes the style's, the tile's bit 8 goes to
  the attribute, a flip mirrors the piece in the style's box and toggles
  its own bit, `oam_max_id` and `oam_update_flag` are kept. Measured on
  luna, frames 60-300: `examples/sprites/metasprite` 61,460 to 27,470
  master cycles a frame for its draw (the function and the two setters it
  called), `examples/sprites/aseprite_pipeline` 30,220 to 15,930. Five
  libtests pin the edges (clipping bounds, the palette default and tile
  bit 8, x bit 8 and the size bit, a vertical flip, the full table).
- perf(compiler): **a loop tests its condition at the bottom, and its body
  does not reload the index.** A block that ended in a jump back to a
  condition (`for`, `while`) now carries a copy of the compare and branch:
  one `jmp` less every turn. And a load at a block's entry is dropped when
  every way in has just loaded or stored the same slot — the body of a
  loop right after its compare. `for (k = 0; k < n; k++) t[k] = 0;` goes
  from 36 to 29 CPU cycles a turn. Measured: the 21 workloads of
  `make bench-sdk` 71,711,592 to 68,797,694 master cycles (-4.1 %; switch
  -14.6 %, sieve -14.0 %, copy -13.2 %, none slower), code 9,348 to 9,608 bytes (+2.8 %: the
  copied test); the library bench is now at or under PVSnesLib on its 14
  rows (`dma`, the last tie above, is at -0.1 %). The static count of
  `make bench` reads 1,238 for 1,236: it adds up the text of a function
  once, and a loop now has its test twice. QBE
  `fbdda87`; `QBE_NO_ROTATE=1`, `QBE_NO_PEEP_ENTRY=1` turn each rule off.
- perf(compiler): **a `switch` skips a test it does not need.** The case
  search is a tree of "equal? below?" tests; a case reached with the value
  just below and the value just above already ruled out can only be that
  value, and is entered without a compare (upstream cproc `863e1e7`).
  Measured on `devtools/sdkbench`: `switch` -3.1 %, `state` -2.7 %, the
  other nineteen workloads unchanged; 85 bytes less code over the bench.
- perf(compiler): **the scaled index of an array access is computed once,
  not in front of every access.** In a loop over parallel arrays
  (`x[i]`, `y[i]`, `dx[i]`…), each load and each store carried its own
  `i * 2` (`lda i / asl a / tax`), a dozen per iteration in such a
  loop. The pass that moves an address next to its
  access (where it becomes the addressing mode) also copied the address's
  operands; it no longer does. On the benchmark against PVSnesLib:
  -52.9 % -> -53.9 % in cycles and -38.4 % -> -39.8 % in size over the
  same twenty workloads (`physics` -59.6 % -> -65.8 %, `collide`
  -41.9 % -> -46.2 %), nothing slower. `QBE_SINK_DEEP=1` restores the
  copies (compiler check `index_once`).

- perf(compiler): **a loop variable is updated in place.** A variable
  that changes around a loop (`i++`, `acc += x`, a value one arm of an
  `if` replaces) had two slots, the value of this turn and the next one,
  and every turn ended by copying one to the other. They share a slot
  when nothing else needs both: `i++` is `lda S / inc a / sta S`, the
  jump back copies nothing, and an `if` that changes an accumulator
  writes the accumulator. Against PVSnesLib over the twenty-one
  workloads: -54.1 % -> -57.0 % in cycles, -43.7 % -> -47.3 % in size;
  the static table goes from 1270 to 1258 cycles (`loop_sum` 81 -> 73,
  `byte_store_loop` 100 -> 96); every row of the library bench stays
  ahead. Four free-running examples show the same pictures one to seven
  frames earlier (shorter boot). `QBE_NO_PHI_SHARE=1` and
  `QBE_NO_OPND_SHARE=1` turn the two halves off (compiler check
  `phi_share`).

- perf(compiler): **a last pass over the generated code writes four
  shorter forms**: an index kept in a slot goes straight to X
  (`ldx.b S` for `lda.b S / tax`), a store of 0 is one `stz`, a counter is
  one `inc` or `dec` of its slot, and a constant stored to several places
  is loaded once. Against
  PVSnesLib over the twenty-one workloads: -57.3 % -> -58.4 % in cycles,
  -47.3 % -> -50.5 % in size (half the bytes); the static table goes from
  1258 to 1236 cycles. On the library bench the `dma` row, a tie since the
  first day, reads +0.1 % (nine master cycles in 17,900): the bench times
  a loop with the call against the same loop empty, and this pass helps
  the empty loop more. `QBE_NO_PEEP_LATE=1` turns it off (compiler check
  `peep_late`).

- perf(compiler): **three things about where a function keeps its values**:
  - a store to a direct-page slot that nothing reads afterwards is removed
    **across branches**. In a large function every slot is shared by
    several values and the older rule ("nobody in the function reads this
    slot") no longer fired;
  - the sixteen direct-page words of a function go to its **costliest**
    values (uses weighted by loop depth), not to the first ones it
    computes;
  - a `static` function with one call site is poured into its caller even
    when it calls nothing and the caller still calls something else. The
    rule that refused that case, written the same morning, had become a
    loss, and it evicted a hot function the day its caller gained one
    cold call.
  Against PVSnesLib over
  the twenty-one workloads: -58.4 % -> -60.1 % in cycles, -50.5 % ->
  -52.3 % in size (`depot` -57.4 % -> -60.0 %). `QBE_NO_PEEP_FLOW=1`,
  `QBE_SLOT_ORDER=def` and `CC_INLINE_LEAF_MAX=16` restore each (compiler
  checks `peep_flow`, `auto_inline`).

- perf(lib): **`textPrint()` writes a run of characters in assembly.**
  The run loop was compiled C, about 170 master cycles a character; it is
  now `asm_textRun` (internal), which reads the string through its far
  pointer and stops at a control character, a byte of 128 or more, or
  column 31, exactly where the C loop did. Measured on
  `examples/basics/timer`, which prints its counters every frame: 91,387
  to 60,046 active master cycles a frame (-34 %). The `text` row of
  `devtools/libbench` (20 characters printed and shown) goes from 59,684
  to 32,316, against 84,676 for PVSnesLib. Line breaks, wrapping
  and the bytes outside the font still go through the C around it.
- perf(lib): **`textPrintU16()` no longer divides.** It made three
  divisions a digit, two of them by a divisor above 255 that the hardware
  divider does not take: about 45,000 master cycles for one number, an
  eighth of a frame for a score. Digits come by subtraction now and go to
  the text buffer in one run. `examples/basics/timer`, which prints one
  counter a frame: 132,211 master cycles of work a frame to 93,849;
  `examples/basics/aim_target`, which redraws seven numbers when its
  target moves, updates every frame instead of every other one.
- perf(runtime): **a 32-bit division or remainder is about four times
  faster.** Both entries ran 32 turns of a 64-bit shift and a 32-bit trial
  subtraction whatever the operands. They share a core now: a divisor
  under 65,536 is divided word by word with the remainder in the
  accumulator, and the first word is skipped when the quotient fits 16
  bits; a wider divisor needs 16 turns. Same results, division by zero included (quotient $FFFFFFFF,
  remainder the dividend).
- perf(lib): **`audioLoadSample()` is 2.7 times faster.** The stream to
  the sound CPU goes three bytes an exchange instead of one, with the CPU
  side in assembly (`audio_stream.asm`) and the driver's receive loop
  rewritten: 650 master cycles a byte instead of 1,766 on
  `examples/audio/soundboard` (18 KB of samples: 31.7 M to 11.7 M).
- perf(lib): **an audio command no longer waits for its own
  acknowledgement.** Volume, pitch, envelope, key on and key off return as
  soon as they are sent; the next command waits, before writing, for the
  one before, and `audioPlaySampleOn()` sends only what changes: a voice
  replayed at the same volume and pitch is one command instead of four.
  Measured on `examples/audio/soundboard`, five notes on fresh voices: the
  time spent sending goes from 60,946 to 41,894 master cycles; a voice in
  vibrato, one command a frame, is the case that gains most. **A
  return code
  changes meaning**: `AUDIO_ERR_TIMEOUT` from one of these functions now
  reports the command BEFORE it. Loading a sample, `audioSetEcho()` and
  the functions that read a state back are synchronous as before.

### Fixed
- docs: `KNOWN_LIMITATIONS.md` has its "Sprite palettes start at CGRAM offset
  128" heading back — the identifier-length entry of 2026-10-12 had replaced
  it instead of sitting above it — and a 🟢 entry for the compiler refusing a
  local that is read before any store (`slot %.1 is read but never stored
  to`: right, but the message names an IR slot, not the variable).
- fix(compiler): **a compiler message names your C file, not a temporary
  file.** The driver runs QBE on a temporary IR file, and every message
  from that stage read `qbe:/tmp/cc65816_ir.XXXXXX:5803: …` — a path that
  no longer exists when you read it. It now reads `qbe:main.c (IR line
  5803): …` (the IR line stays: `CC65816_KEEP_IR` saves the file it counts
  in). And a C identifier longer than the 79 characters QBE names allow
  is refused with the limit and the start of the name, where the message
  was "identifier too long" alone (negative check `identifier_too_long`).
- fix(compiler): **`(c ? 1L : 0L) % d` stopped the compiler with an
  internal error.** A 32-bit divide or remainder whose first operand is a
  condition used as a value ("%x has no stack slot and is read from the
  stack"): the four 32-bit operations read that operand from the stack
  after pushing the second, and one rule assumed it was still in A. A
  refusal, never wrong code. Found by the differential hunt on the loop
  change above (seed 364296 of `difftest_stmt.py`; the compiler before it
  stopped on the same program). Check `div32_cond_operand`.
- fix(compiler): **a string literal is `const char[]`.** A literal is ROM
  data in a bank the linker picks, and only a read through a `const`
  pointee is a far read. C types a literal `char[]`, so a literal handed
  to a plain `char *` (`void f(char *s)` called with `"WXYZ"`) was read
  from bank $00 at run time: a wrong byte, no diagnostic, and the link
  guard said OK because no symbol is named in such a read. Typed `const`,
  as in C++:
  - `char *p = "abc";` and a literal passed to a `char *` parameter are
    **refused** ("assignment to pointer discards qualifiers"): declare the
    pointer `const char *`. The library and the 86 examples needed no
    change;
  - `"0123456789ABCDEF"[n]` now compiles to a far read (the link refused
    it, with a message that blamed the C), and `*"a"` compiles (it stopped
    the compiler on "unimplemented expression");
  - a store to a literal (`"abc"[0] = 'x'`, which did nothing at run
    time) is refused;
  - `char a[] = "abc";` and tables of `const char *` are unchanged.
- fix(compiler): five fixes taken from upstream cproc after a review of
  its 97 commits since our fork point. Two programs that stopped the
  compiler on an internal error now get a diagnostic (a struct assigned
  to an int; a flexible array member given an initialiser); two invalid
  declarations are refused instead of accepted (`int restrict r;`,
  qualifiers inside a nested array parameter); the message for a `for`
  without its parenthesis no longer says "while".
- fix(compiler): **a hex escape stops at the first character that is not
  a hex digit.** `"\x7Fw"` compiled to one byte, 0xC0, instead of 0x7F
  followed by `w`: the frontend took every letter a to z for a digit, so
  the escape ran on through the letters that followed and kept the low
  byte of the sum. No diagnostic. A string whose escape was followed by a
  digit, a space, punctuation or the end of the string was right; one
  followed by a letter from g to z (or G to Z) was wrong. Inherited from
  upstream cproc (in on 2026-04-24, fixed there on 2026-05-02). Compiler
  check `hex_escape_stops`.
- fix(build): `make clean` in the SDK, or `make` in a project, no longer
  waits for ever when `bin/` holds no compiler and the standard input is
  not a terminal nor closed (a job started in the background):
  the checksum of the compiler binaries was `cksum` with no file to read,
  which reads its standard input. It now reads `/dev/null`.
- fix(lib): **`audioLoadSample()` could time out, and every audio call
  after it, depending on where the vblank interrupt fell.** At the end of a
  load the sound driver showed the acknowledgement of the last exchange for
  about 40 of its cycles only, then its end mark; a console taken by its
  NMI handler in that window never saw the acknowledgement, gave up, and
  left the driver waiting for an answer that no later command gives. Rare
  with a short handler, more likely the longer the
  handler. The end of the stream is rewritten so that every value one side
  waits for is held by the other until answered. Present since the audio
  module's rewrite.
- fix(compiler): **`(u8)v` after a loop that shifts a signed char right
  kept the sign's high byte** (silent). `v >>= n` in a loop on an `s8`,
  then `(u8)v` used in a 16-bit or 32-bit expression: the mask of the
  cast was dropped, so a negative `v` gave 0xFFxx where 0x00xx was
  expected. The width analysis inherited from QBE assumed "fits 8 bits"
  while going round the loop and reused the assumption for a narrower
  question. Found by the differential test on a new seed range (one
  program in 40,000), fixed in `copy.c`; compiler check `width_cycle`.

- fix(compiler): **a shift by a constant count narrowed by a cast gave 0**
  (silent). `x >> (s16)(3 + 0x20000000UL)` shifts by 3; the count reached
  the code generator un-narrowed, 536870915, and was read as "16 or more".
  A count held in a variable was right. Found by the differential test
  (three expressions in 144,000), fixed in `w65816/isel.c`; compiler check
  `shift_count_word`.

- fix(compiler): **a `RAM_CODE` function could be inlined into a caller
  in ROM** (silent). A `static` function marked `RAM_CODE` (`__ramcode`:
  code that must run from the RAM window while a coprocessor owns the ROM)
  with one call site was a candidate for whole-function inlining like any
  other, and its body then ran from wherever the caller was. A function
  with a section of its own is never copied into a caller any more. Found
  by the Super FX library test ROM, which stopped finishing when another
  rule stopped hiding the case; compiler check `ramcode_not_inlined`.
- fix(examples): **tetris enabled its gradient HDMA in mid-frame**, by a
  raw write to `$420C`, without the channel's table address and line
  counter being set (the hardware loads them at the start of a frame
  only). For the rest of that frame the channel wrote to CGADD / CGDATA
  whatever those registers pointed at — a few palette entries took values
  from the direct page, the same at every boot, on colours the screen
  does not show. A compiler change moved what the direct page held and
  the playfield border turned green. It now goes through `hdmaSetup()` /
  `hdmaEnable()`, in VBlank; no other example writes `$420C` by hand.

### Changed
- test: the libtests ROM runs 4 M instructions (3 M before): the glyph
  reference written in C on far pointers needs the fourth.
- fix(examples,docs): **no example sets HDMA on channel 0 any more.** Four
  did (`hdma_wave`'s hand-built table, `hdma_indirect_gradient`,
  `window_multi_hdma`, `perspective_rotate`'s four channels 0-3), and
  channel 0 is the DMA helpers': `dmaCopyVram` and friends rewrite its
  registers at every call, so an HDMA armed there breaks at the next
  transfer — the examples only worked because they transfer before they
  arm. They use channels 2 to 5 now; `hdma.h` says why 0 and 1 (the
  NMI's text flush) are taken and 7 (the OAM upload) forbidden; the four
  manifests pin the new masks and the tutorials follow.
- refactor(lib): **the audio module's sample table leaves the plain RAM
  band.** `sample_mirror` (64 samples, 512 bytes, reached only by name in
  `audio.c`) is `FAR`: a ROM that links `audio` gets 512 bytes back below
  `$2000`, where plain C variables and the stack live
  (`examples/audio/echo`: 1,550 to 1,038 bytes used; its free figure goes
  from 6,496 to 6,880, since the band is counted from its highest section
  and the OAM table is fixed at `$0300`). Header unchanged. Audio: `echo` re-captured (`luna
  diff --audio --align-onset`: MATCH, max delta 0.08 %, shift 2 samples).
- test(bench): the benchmark against PVSnesLib gains a twenty-first
  workload, `depot`: eighteen agents in two crews, thirty bursts of
  sixteen decisions — parallel arrays indexed by the agent, small helpers
  called from loops, values live across a call, a table indexed by
  row * 9 + column, 32-bit sums in two halves. OpenSNES: -54.7 % cycles, -49.8 % size.
  With it the total reads -54.1 % and -43.7 % (`docs/BENCHMARK.md`).
- test(bench): the `dist` workload is rewritten: every point of one group
  against every point of another, with the textbook "larger side plus
  three eighths of the smaller" for the distance. Same shape
  (nested loop, two absolute values, a static function with one call
  site): -66.2 % cycles, -47.6 % size. Total over the twenty-one
  workloads: -57.3 % and -47.3 %.

## [0.49.0] — 2026-10-10

The release that carries the API meant for 1.0, without being 1.0. Against
0.48, the forty-seven names deprecated through the earlier releases are
gone (twenty constants, `OAM_SET_GFX_BANK`, twenty-six renamed functions),
`hdmaEnable()` / `hdmaDisable()` take a channel number and `dmaTransfer()`
a far pointer; `docs/UPGRADING.md` gives each replacement and
`opensnes upgrade <folder>` reads a 0.48 project against the list.

This section was headed `[1.0.0]` on `develop` from 2026-10-05 to
2026-10-10, and the tree called itself 1.0.0 in that interval without a
tag. The owner renamed it on 2026-10-10: the public API is the one 1.0 is
expected to freeze (`docs/STABILITY.md`), but 1.0 waits for the compiler
and library work still under way (issue #166), for the examples to be reviewed and their assets redone,
and for the console session of the hardware protocol
(`docs/HARDWARE_VERIFICATION.md`). Nothing below changes with the name.

### Added
- **`opensnes-tileset convert --column-major`** (tools): also writes `<stem>.cmap`, the entries of the map
  column after column, and declares `<name>_cols[]` in the `.inc` — the
  entry of column c, row r at byte `(c * height + r) * 2`. A game that
  scrolls a map larger than the screen in both axes feeds its tilemap a
  row and a column at a time; a row of the `.map` is one block in ROM, a
  column was not, and the column order had to be built in RAM at boot
  for a table known at build time. `column-major =
  true` in the asset's settings file. Refused for Mode 7, `--pages` and
  the three sizes written in screens. Three golden cases, the transposition checked
  independently on a 16x8 map.
- **`opensnes-sprite sheet --compact`** (tools; issue #165): each distinct
  block of the sheet is written once to the `.pic` — with `--flip`, a
  block and its mirrors count as one — and `<stem>_blocks.inc` holds one
  word per block of the sheet: the stored block, and the OAM flip bits.
  `--flip` alone never made the `.pic` smaller: it only marked mirrors in
  the metasprite table, and without `--metasprite` it changed nothing at
  all.
  Three golden cases on a reproduction sheet (A, A mirrored, B, B
  mirrored: two blocks kept, table `0, 0|X, 1, 1|X`).
- **`vramQueuePushSprite(src, addr, size_px)`** (lib, module `vramqueue`;
  issue #165): one frame of a streamed sprite in one call — its
  `size_px / 8` strips, 512 bytes apart in the sheet `opensnes-sprite
  sheet` writes and 256 words apart in VRAM. All of them are noted or
  none (0 is returned when they do not fit, or under 8 pixels).
- **`<snes/vramqueue.h>`: VRAM uploads noted during the frame, sent in
  VBlank by one routine** (lib, module `vramqueue`; issue #165).
  `vramQueuePush(src, addr, size, step)` notes a transfer (it returns 0
  when the 32 entries are taken), `vramQueueFlush()` sends them all, one
  DMA each; `VRAM_QUEUE_COLUMN` steps 32 words for a tilemap column, an
  entry of 0 bytes is skipped. Both in assembly: as a C macro, the five
  indexed stores of a push cost three times the call. **It buys VBlank
  time, not time**: six 128-byte transfers cost 21,700 master cycles
  queued against 16,600 by six `dmaCopyVram()` calls, but 10,700 of them
  in VBlank instead of all 16,600 (`devtools/libbench`, rows `vramc`,
  `vramq`). Five assertions in the library test ROM, VRAM bytes included.
- **`oamPlaceWorld(&batch, cam_x, cam_y)`: the sprites of a scrolling
  game placed in one assembly call** (lib, module `sprite`; issue #165).
  For each sprite of an `OamWorldBatch` (arrays of world x, world y, tile,
  attribute): subtract the camera, cull by the sprite's size on both
  axes, write the OAM entry and the ninth x bit or hide the sprite, and
  say which were placed in `visible[]`. The loop every scrolling game
  writes. Measured on a scene of 19
  sprites, 13 on screen ( `devtools/libbench` rows `worldc`, `world`):
  31,379 master cycles a frame against 63,783 for the same loop in C
  writing `oamMemory[]` directly — 1,650 a sprite. Twelve words asserted in the library test ROM: the
  four edges, partial visibility on the left and at the top, the
  high-table bits of neighbours, `visible[]`, a batch cut at sprite 127.
- **`oamGetX(id)`, `oamGetY(id)`** (lib, module `sprite`): read a
  sprite's position back from the OAM shadow — the 9-bit X, and the y that
  was given to `oamSetY`, not the raw byte the library stores one less.
  The migration guide listed them as a gap; it also listed
  `setPaletteColor` as one, which `setColor(index, color)` has always
  covered.
- **`<snes/string.h>`: `memcpy`, `memmove`, `memset`, `strlen`, `strcmp`,
  `strcpy`, `strncpy`** (lib, module `string`): the SDK had none of them,
  while its own migration guide told you to use `memcpy`. Written in
  assembly, each follows the full 24-bit pointer on both sides, so it
  works between ROM, plain RAM and `FAR` RAM — which a C loop over a
  plain pointer cannot do, since it reads bank $00. One section per
  function: a ROM links only those it calls. Standard prototypes at this
  target's widths (a size is an `unsigned int`, 16 bits); a destination
  is typed `FAR`, the type every pointer converts to. Twenty-four
  assertions in the library test ROM cover odd and even counts, both
  directions of an overlapping move, a zero count and bytes above 0x7F.
- **`make test-difftest`** (testing): the differential compiler test, in
  `make tests` with a fixed gate (ten pinned expressions and fifteen seeds)
  and `SEEDS=A-B` to hunt. The expected values come from a model of C's
  integer rules that clang checks under a 16-bit-int target. It also runs
  `testing/difftest_stmt.py`, the same on small generated programs (eleven
  pinned functions and nineteen seeds).
- **`opensnes budget` and `opensnes release`** (tools): the two commands
  the project tool still lacked. `budget` builds and prints one report of
  what the game uses of the console — ROM bank by bank, the C variables'
  8 KB and the FAR band, the save RAM, the VRAM and CGRAM of the assets.
  `release [--tag TAG] [--out DIR] [--no-test]` makes the ROM to hand
  over: a build from nothing, the project's tests in luna, the header and
  checksum read back, then `release/<name>[-TAG].sfc` with its CRC32 and
  SHA-1; a failing build, test or checksum releases nothing.
- **`opensnes-rom inspect` and `opensnes-rom budget`** (tools): `inspect`
  reads a ROM's cartridge header (title, mapping, coprocessor, sizes,
  save RAM, region, version), recomputes the checksum against the header
  (exit 1 when it is wrong) and gives the CRC32 and SHA-1; `budget` is
  the report behind `opensnes budget`, with `--json` per bank.
- **`opensnes` is a compiled program** (tools): the project CLI — `init`,
  `build`, `clean`, `run`, `test`, `doctor`, `upgrade` — was the shell
  script `scripts/opensnes`; it is `tools/opensnes`, built and installed
  with the other tools, on the family's command line (`--help` per
  subcommand, `--json` for `doctor` and `init`, the four exit codes).
  `init` writes byte for byte the files the script wrote and `upgrade`
  prints the same lines; the release zip now holds no script a user runs
  except `install-luna.sh` and the `cc65816` wrapper. What changes for a
  user: `doctor` exits 1 when something a build needs is missing, checks
  `make` and the 1.x tools, and no longer asks for `python3`; `init`
  refuses a name make cannot hold (a space); `run` opens the `TARGET` of
  the Makefile rather than the first `.sfc` found; `build` and `test` no
  longer print make's "Entering directory"; the short options `-t`, `-c`,
  `-e`, `-u` are gone (long options only, as everywhere in the family).
  `make release-smoke` now builds and tests its scaffolded project through
  the CLI, with no `OPENSNES_HOME`, on the three OSes.
- **`opensnes-save`** (tools): battery save files, the tenth tool of the
  1.x family. `new` writes the blank `.srm` a ROM expects — the size its
  header declares at `$FFD8`, or the expansion RAM of `$FFBD` on a Super FX
  cartridge (8 KB, 32 KB and 64 KB on the SDK's LoROM / HiROM, SA-1 and
  Super FX ROMs, the sizes of the files luna writes); `inspect` says how
  much is written and where, and with `--rom` refuses a save of another
  size; `get` and `set` read and patch bytes at the offsets the game gives
  `sramLoadOffset()` / `sramSaveOffset()`; `diff` lists the ranges in which
  two saves differ. A save made with `new` + `set` is byte for byte the one
  luna's `srm_out` wrote for `memory/save_game`, so a test manifest can
  start from a prepared `srm_in`. No checksum or version check: the SDK
  defines no save format yet.
- **`opensnes-text`, `opensnes-palette`, `opensnes-image`** (tools): three
  more tools of the 1.x family (9 of 11). `opensnes-text font` turns a
  picture of the 96 glyphs into the text module's tiles (indexed, grey or
  RGB source; `--bpp 2|4`) with the `.inc` / `_data.as` glue — font2snes's
  tiles byte for byte. `opensnes-palette plan` is the project's palette
  plan as a composed asset (`res/palettes.toml`: `bg = [...]`,
  `sprite = [...]`, `cgram = true`) → `PAL_<NAME>_CGRAM` / `_SLOT` /
  `_COLORS` and an optional 512-byte CGRAM image, run by the build after
  the pictures' conversions; `quantize` makes an indexed PNG of RGB art
  (`--colors`, `--round`, `--palette FILE.pal|.png`, `--scale`, `--align`);
  `inspect` reads `.pal` files — palplan's plan and img2snes's PNGs byte for
  byte. `opensnes-image hicolor` converts a 256x224 picture to the HiColor
  contract (896 sequential 4 bpp tiles, one 16-colour palette per 64x8
  segment, median cut + k-means per segment) and `perspective` writes the
  Mode 7 perspective-rotation HDMA tables from `res/perspective.toml`
  (`angles`, `lines`, `zoom`) — krom's tables byte for byte, which the
  golden suite keeps as the reference; the two maintainer scripts they
  replace (`devtools/hicolor64.py`, `m7ptables.py`) are gone, and so is the
  last Python an example's assets needed. `games/rpg` plans its sprite
  palettes from `res/palettes.toml`, `color/hicolor_1792` converts its
  sunset and `mode7/perspective_rotate` regenerates its tables from a
  settings file; all three lose their `data.asm`.
- **`opensnes-level`** (tools): the level tool of the 1.x family. `convert`
  takes a Tiled JSON map and the `.map` its tileset's conversion wrote
  (`--tileset`, `tileset = "tiles.map"` in `res/<level>.tmj.toml`) and writes
  `<layer>.m16`, `.b16`, `.t16`, `.o16`, with `--entities`, `--quadrant`,
  `--collision` for the entities header, the quadrant map and the per-cell
  collision grid, plus the `.inc` / `_data.as` glue (`mapLoad(town_BG1_map,
  town_tiledef, town_tileattr)`); `inspect` reads a level without writing.
  The converter is tmx2snes's, extracted to `tools/tmx2snes/src/level.c`
  with a buffered error path; tmx2snes's goldens are the family's (byte
  for byte). The build converts a level after the other assets, so the
  tileset's `.map` is fresh. `maps/map_scroll` and `maps/tiled` convert
  their levels this way and lose their last `data.asm` (`games/mapandobjects`
  has no Tiled source for its level and keeps the binaries).
- **`opensnes-sample`, the first tool of the 1.x family** (tools): WAV → BRR
  with `encode` (the `.brr` and a `.h` of its sizes and loop offset) and
  `inspect` (what a `.wav` or `.brr` holds and costs in ARAM), long options,
  `--help` that says everything, `--json`, four exit codes, a TOML settings
  file beside the asset (`<input>.toml`, written by `--save`, read on every
  run). Same encoder and same bytes as `wav2brr`, whose golden suite its own
  reproduces; `wav2brr` stays shipped one more release. The command line,
  messages and settings code is `tools/common/cli.c`, shared by the family;
  the contract is `docs/tools/CONVENTIONS.md`.
- **`opensnes-music`** (tools): Impulse Tracker modules → SNESMOD soundbank
  with `bank` (`NAME.asm`, `NAME.h`, `NAME.bnk`, same bytes as
  `smconv -s -n -p NAME`, whose golden it reproduces), `spc` (a standalone
  `.spc` per module) and `inspect` (patterns, instruments, samples, and the
  SPC RAM each module takes against the 57 957 bytes a module may use).
  `smconv` stays shipped one more release.
- **`opensnes-rom check`** (tools): the post-link checks of a user build in
  one compiled tool — the bank $00 ROM ratchet, the C RAM band budget and
  the far band figure, the data-init sentinel, the bank-blind read guard,
  the NMI / WRAM-port race lint, the asset inventory line. Same verdicts and
  same figures as the five Python scripts on the 99 built ROMs of the
  repository; `make/common.mk` calls it instead of them, so a game
  developer's `make` no longer needs Python (two-audiences rule).
- **`opensnes-sprite`** (tools): the sprite artist's tool. `sheet` cuts an
  indexed PNG or BMP into 8/16/32/64 blocks and writes the tiles in OBJ
  VRAM order, the palette, the `.inc`/`_data.as` and, with
  `--metasprite W H`, the `_meta.inc` table (`--flip` dedups mirrored
  blocks into OBJ_FLIPX/Y entries); `anim` turns Aseprite's
  `--data --list-tags` export into `<stem>_anim.h`, one AnimClip per tag;
  `inspect` gives blocks, tiles, VRAM bytes and colours. gfx4snes's and
  aseprite2snes's converters are linked as libraries: the golden suite
  compares the outputs with both tools' own goldens, byte for byte (the
  anim header differs by its generator line only). Both 0.x tools stay
  shipped one more release; aseprite2snes's converter became `anim.c`,
  which the 0.x tool itself now calls.
- **`opensnes-tileset`** (tools): the background artist's tool. `convert`
  cuts a picture into tiles, deduplicates them (and their mirrors with
  `--flip`), writes the tileset, the tilemap (Modes 1, 5, 6, 7; `--pages`
  for 32x32 pages; `--offset`, `--priority`) and the palette, with
  `--rearrange` and `--palette` for the palette banks; `inspect` gives the
  bound before deduplication, the map size and the banks touched. gfx4snes's
  map path linked as a library: its golden and its pixel oracle (every pixel
  decodes to the source's colour, with and without `--rearrange`) are the
  suite. The hardware limits (1024 tiles, 256 in Mode 7, one palette bank per
  tile) are refused with the position named.
- **The build converts assets from their settings files** (build): every
  `<asset>.toml` that names an `opensnes-*` tool is converted before the
  first object (`ASSET_TOML`, one `.done` stamp per file), and the
  `<stem>_data.as` fragments the tools write are included by
  `assets_gen.asm`. The
  `starter/` and `examples/sprites/aseprite_pipeline` are built this way:
  no `data.asm`, no conversion rule in the Makefile, the symbols
  (`player_tiles`, `hero_tiles`…) come from the generated `.inc`.
  `opensnes-sample encode` writes its `_data.as` fragment too, and its
  `.h` declares the `extern` symbols. A hand-written `data.asm` and the
  `GFXSRC` rule keep working.
  The glue speaks `asset.h`: `res/<name>.inc` declares
  `<name>_tiles` / `<name>_pal` / `<name>_map` (each with `_end`) and a
  ready `DECLARE_GFX_ASSET` / `DECLARE_BG_ASSET`, so `#include
  "res/town.inc"` then `bgLoad(0, &town, …)` is the whole load; every
  `<name>_data.as` carries one `ASSET_SECTION` per blob, a blob above 32 KB
  is cut in bank-sized parts (`<name>_tiles`, `<name>_tiles_1`), and an
  LZ77 or cut tileset gets plain `extern`s instead of a bundle. A `FILE`
  option read from a settings file (`palette = "town.pal"`) is relative to
  that file, and `--save` writes it that way.
- feat(examples): **`chips/sa1_save`** and **`chips/superfx_save`** — a boot
  counter kept in the SA-1's battery-backed BW-RAM and in the GSU's Game Pak
  RAM: each power-on reads the saved value, adds one, saves and prints both.
  The two chip save paths had no example with a visible result; they are
  rows 25 and 26 of the console protocol, and on luna the power-cycle
  chains `h_`/`i_sa1_save_boot*.toml` and `j_`/`k_gsu_save_boot*.toml`
  assert 1 then 2 across a battery file. 91 examples.

### Changed
- **A ROM carries only the library code it uses** (build): the link now
  drops every section nothing refers to (`wlalink -d`, on by default,
  `LD_DISCARD=0` to go back). A module is still listed in `LIB_MODULES` as
  before; what is left out is decided function by function. A program that
  only calls `consoleInit()` went from about 9.8 KB of bank $00 to 2.4 KB;
  the tightest example, tetris, goes from 1.9 KB of free code bank to
  10.7 KB (`likemario` from 5.2 KB to 13.0 KB) and unused library variables no longer take
  plain C RAM. Every example renders the same frames and plays the same
  audio as before. Two things to know: a variable or function nothing
  refers to is not in the `.sym` any more, and addresses in RAM move —
  a test or a script that hard-codes one must read it from the `.sym`.
- **luna pinned at v1.34.0** (testing): from v1.32.0, through v1.33.1.
  The whole suite is green and no frame, audio or WRAM baseline moves;
  `baselines.json` and `audio.json` are re-stamped, `docs/tools/luna.md`
  regenerated from the new `--help`. The harness now compares
  `rom.checksum` with luna's `rom.checksum_computed` on every ROM. v1.33.0
  fixed how mosaic blocks are drawn and nothing of ours noticed: a new
  manifest, `transition_mosaic_picture.toml`, hashes a frame with the
  mosaic on (it fails on v1.32.0). v1.34.0 answers two requests of ours:
  `--power-on random` also fills the cartridge RAM no battery keeps (Super
  FX Game Pak RAM, SA-1 BW-RAM and I-RAM), and a bare name resolves to its
  only `name.<source>` static.
- **A project test names a variable as the C does** (tools, docs): the
  manifests `opensnes init --template game` writes, and the guide, say
  `player_x = 120` where they said `"player_x.main" = 120`; luna v1.34.0
  resolves the bare name of a file-scope `static` and asks which one when
  two sources define it.
- **`cc65816` is a compiled program** (compiler, build): the driver that
  runs the host preprocessor, `cproc-qbe` and `qbe` was a bash script
  (`compiler/scripts/cc65816`); it is `compiler/cc65816/cc65816.c`, built
  with the toolchain. Same options, same messages, same exit codes, and the
  same assembly for every translation unit of the library and the examples.
  The preprocessor is `cc`, then `clang`, then `gcc`, or whatever
  `CC65816_CPP` names; `opensnes doctor` accepts the same three. Nothing in
  `bin/` is a script any more.
- **A user build runs no Python at all** (build, tools): the last call of
  `make/common.mk` — the 0.x-name scan, `devtools/check_upgrade.py` — is
  `opensnes upgrade [-q] [--removed-only] <folder-or-file>...` in the
  `opensnes` CLI (see Added: compiled the same day), same hits on a project using all 46 removed
  names. The build runs it only when a source fails to compile (after the
  clang pre-pass or after `cc65816`), so a current project sees nothing,
  where the Python scan nagged every `hdmaEnable()` call on a machine
  without clang. The lists are `make/removed_api.txt` (moved from
  `devtools/`) and `make/changed_api.txt`, shipped with `make/`; the
  release recipe copies nothing from `devtools/` any more, and the doc
  sentinel's new anchor 17 fails if an interpreter comes back.
- **One author for every commit** (ci, devtools): Dependabot is gone
  (`.github/dependabot.yml` removed, its PR #163 closed, the
  `msys2/setup-msys2` bump it proposed applied by hand) and
  `lint_commits.py` now checks the author and the committer of every
  commit in a push range, and of the commit being made through the
  `commit-msg` hook: the maintainer's identity only — no bot, no tool, no
  `noreply` committer (`.claude/rules/commits.md`, "One author").
- **The quantizer sorts deterministically** (tools): img2snes's median cut
  broke sort ties by whatever the C library's `qsort` did, so the same art
  quantized to different bytes on different OSes; the comparators now break
  ties by index and the two goldens are re-recorded (error against the
  source within 0.4 % of before). `opensnes-palette quantize` shares the code.
- **`make/common.mk`**: the late conversion tier (after the pictures) is now
  any level and any palette plan (`LATE_STAMPS`); the `PALPLAN` variable is
  gone with the rpg's hand-written rule; `clean` removes the perspective
  tables.
- **A project's `make test` is `luna test`** (build): the tests of a user
  project are luna's own manifests, one `test/<name>.toml` each (`rom`,
  `frames`, `input`, `[[checkpoint]]` values by symbol name,
  `asserts.fbhash`), run by the pinned luna (`LUNA ?=`); `make test-update`
  rewrites the visual baselines in place. The game template ships
  `test/boot.toml` and `test/walk_right.toml`. `testing/project_test.py`,
  its `default_steps` / `steps` format and the `test/baselines.json` are
  gone, and the release zip ships nothing of `testing/` but
  `luna.version`.
- refactor(examples): 28 of the 50 hand-written `data.asm` are gone and 13
  more hold only what no tool converts (tmx2snes levels, HDMA and sine
  tables, assembly helpers, binary fonts, RAM sections): 43 examples convert
  their pictures, sheets and samples from a `res/<asset>.toml` beside each
  source (`opensnes-tileset`, `opensnes-sprite`, `opensnes-sample`) and
  include the generated `.inc`. Every regenerated output is byte-identical
  to the old tool's and every ROM draws the same pixels; the WRAM baselines
  that moved did so by the copies of relocated asset addresses, checked byte
  by byte (`luna wram-trace`).
- docs(examples): the learning ladder of `examples/README.md` is numbered
  1 to 55 in reading order (the lettered rungs `15c…15n`, `22b`, `42c…42g`
  were the order of the additions); thirteen READMEs put the lesson before
  the build command.
- **The SDK zip holds only what a project build needs** (build): no built
  examples and no generated HTML inside it any more. Compressed, they were
  14 MB of a 40 MB archive (v0.46.0, linux arm64), re-shipped for every
  OS; the examples now ship once per version as
  `opensnes-examples_<version>.zip` (`make release-examples`: sources,
  assets, every ROM built, 4 MB) and the documentation is the online site.
  What remains is the seventeen static binaries of `bin/` (23 MB
  compressed) and the library; `release_smoke.py` still proves the zip
  builds the starter and a scaffolded project.
- **A user build no longer runs Python for the ROM-size header bytes**
  (build): `ROMSIZE` and the Super FX RAM size are shell arithmetic in
  `make/common.mk`, and the 0.x-name hint on a compile error is skipped
  when `python3` is absent. Eight `python3` calls remain on a user's
  `make` (the post-link checks); they are to be replaced by a compiled
  `opensnes-rom check` under the two-audiences rule
  (`.claude/rules/two_audiences.md`): the game developer gets compiled
  tools and no interpreter, the contributor keeps the Python.
- **Contributor tooling tidied** (devtools, luna-test): `tools/README.md`
  and `devtools/README.md` describe the files that exist and who runs
  them; `make test-devtools` runs the six unit tests of the sentinels and
  the harness locally, as `lint.yml` does; the orphaned generators
  (`gen_hud_bar`, `brr2it`, the Python `font2snes`, `hicolor64hires`) and
  the one-shot MCP prototypes are gone.
- **The test harness is `testing/`, with its fixtures** (testing): the
  luna harness left `tools/luna-test` so that `tools/` means "shipped";
  `testing/lib` is the one module the harness scripts and the fixture
  tests import (luna resolver, pin, corpus, probes); the twenty ROM
  fixtures (`libtests*`, the compiler runtime ROMs, the stress ROMs,
  `benchrom`) gathered under `testing/fixtures/` with one list in the
  `Makefile` (`make fixtures`) where three targets each spelled out a
  different subset. The zip's `make test` path follows (`testing/`).
- **`dmaTransfer(channel, mode, src, destReg, size)` takes the source as
  one far pointer** (lot F of the 1.0 plan): the bank comes from the
  pointer, like every `dmaCopy*` helper; the six-argument form of 0.x no
  longer compiles. The fixture's CGRAM vector keeps it covered;
  `check-upgrade` names the call.
- **`hdmaEnable(channel)` / `hdmaDisable(channel)` take a channel number**
  (lot E of the 1.0 plan, API decision D1 second step): 0-7 like the other
  twenty functions of `hdma.h`; a value above 7 is refused and changes
  nothing, so a 0.x mask left behind (`0x40`, `0x0F`, `1 << 6`) fails
  visibly. `hdmaEnableMask` / `hdmaDisableMask` stay for several channels at
  once. The fixture asserts both forms and four refused values;
  `check-upgrade` still lists every call. No `OPENSNES_DEPRECATED`
  declaration is left in the headers.
- test(devtools): the GSU fixture runs the presentation paths no ROM
  exercised (chips audit PF5): `gsuFrameBytes()` for every height and
  depth (`SCMR_H160`, `SCMR_H192`, 2/4/8 bpp, OBJ mode), the refusal of
  two 48 KB frames in 64 KB, a real 160-line frame checked at its last
  byte in VRAM, `GSU_PRESENT_ON_LAG_FRAMES` (the frame stays in flight
  across 30 frames of a main thread that never parks without the flag,
  lands with it), a save while a frame moves, and the whole fixture again
  under `region = "pal"` (`libtest_gsu_cached_pal.toml`, the 312-line path).
- build(devtools): `make lint` ratchets the hard-coded width classes of
  cproc's QBE emitter (`check_cproc_widths.py`, 19 known sites outside
  `qbetype()`): a new `'w'` / `'l'` / `ILOADW` / `ISTOREW` literal fails
  until it is reviewed against this target's sizes — the class of the
  `funccopy`, `zero()` and bit-field miscompiles found one consumer at a
  time (compiler audit PF3).
- docs(lib): `superfx.h` no longer offers `$A0` as "IRQ mask + fast
  multiply": the launchers run the GSU at 21 MHz and clear MS0 before
  writing CFGR ("MS0 must be zero in 21MHz mode", fullsnes), so the value
  reaches the register as `$80`; `superfx_hello` asks `$80` instead of a
  fast multiply it never got; the GSU fixture's own C launch masks the bit
  too (chips audit S1, doc side; the mask itself landed on 2026-10-04).
- docs: the five visual tutorials (Mode 7, colour math, window, mosaic,
  HDMA) open on a screenshot of the example they teach from, taken from
  the example's own README image (docs audit rec 10 — no tutorial had an
  illustration).

### Removed
- Five examples whose lesson another one already taught (examples
  rationalisation):
  `input/move_sprite` (two_players), `color/hicolor_blend` (hicolor_1792),
  `color/gradient_9bit` (hdma/gradient_colors), `backgrounds/mode5`
  (mode5_hires), `basics/random` (the lib's `rand`); each absorber's README
  carries what the retired folder said. 91 → 86 examples.
- The twenty-six renamed functions (lot C of the 1.0 plan), with their
  bodies and fixture vectors: `audioUpdate`, `colorMathEnable`,
  `consoleInitEx`, `getRegion`, `rand`, `srand`, `dmaCopyVramBank`,
  `dmaCopyCGramBank`, `dsp1Parameter`, `dsp1Present`, `hdmaSetupBank`,
  `padRaw`, `scopeButtonsDown`, `nmiSetBank`, `irqSetBank`, `LzssDecodeVram`, `ease_in_quad`,
  `ease_out_quad`, `mode7SetPivot`, `mosaicEnable`, `profileGetFrameCount`,
  `sa1Init`, `snesmodSetSoundTable`, `snesmodAllocateSoundRegion`,
  `oamDrawMeta`, `oamDrawMetaFlip`. Each replacement is in
  `docs/UPGRADING.md` and `devtools/removed_api.txt`; `oamDrawMeta`'s loop
  stays as the internal body of `oamDrawMetasprite()` (lot D). Only
  `hdmaEnable` / `hdmaDisable` keep their warning until their own lot.
- The twenty deprecated constants and the `OAM_SET_GFX_BANK` macro (lot B of
  the 1.0 plan): `WINDOW_BG1`..`WINDOW_OBJ`, `COLORMATH_BG1`..`COLORMATH_OBJ`,
  `MOSAIC_BG1`..`MOSAIC_BG4` (all `LAYER_*` of `video.h`, same values),
  `BGMODE_MODE0/1/2/3/7` (`BG_MODE0`..`BG_MODE7`) and `OAM_SET_GFX_BANK`
  (`OAM_SET_GFX` reads the bank from its pointer). `docs/UPGRADING.md` keeps
  the table; `devtools/removed_api.txt` lists them for `make check-upgrade`,
  which now reports a removed name as well as a still-deprecated one; the
  doc sentinel (anchor 16) fails any page, example or template that teaches
  one. No example used them; every ROM is byte-identical.

### Performance
- **A function that calls keeps its short-lived temporaries in the direct
  page** (compiler; issue #166): until now only a function that calls
  nothing had its temporaries there (`lda.b`, no frame to build); one call
  anywhere and every temporary went to a stack frame. Now a temporary that
  is not live across any call gets a direct-page slot — whatever the callee
  does with that block, the value is dead by then — and only what a call
  crosses stays on the stack. On the bench against
  PVSnesLib: total -50.8 % -> -52.9 % in cycles, -37.3 % -> -38.4 % in
  size (`sort` -42.9 -> -53.9 %, `collide` -32.9 -> -41.9 %, `entities`
  -57.2 -> -62.3 %), the stack no deeper on 19 workloads of 20 (18). The
  library bench gains too, its C functions being functions that call:
  `text` 67,392 -> 62,840, `frame` 142,167 -> 138,384, and `oamxy` and
  `dma` are no longer behind PVSnesLib (13 rows of 13). `QBE_NO_DP_TEMPS=1`
  turns it off. Validation: the 86 examples show the same pictures (four
  free-running ones a frame earlier, the boot being a frame shorter:
  re-captured, with the three manifests that pinned an animated value at a
  frame); 200,000 generated programs and 96,000 generated expressions on
  new seeds, clean. Eight compiler checks that pin a stack mechanism now
  compile with the feature off (an `env` line in their `.checks`), and a
  new one pins the feature.
- **A `static` function with one call site is its caller's code**
  (compiler; issue #166, pattern 9): when a function is not exported, its
  address is not used and the file calls it from exactly one place, its
  body replaces the call — loops and `if`s included — and the function is
  not emitted. Nothing to write and no size to pay: the code exists once
  either way, without the pushed arguments, the `jsl` and the `rtl`. A
  function called from several places is copied only where the source says
  so: `static inline`, up to 160 instructions of IR (`CC_INLINE_MAX_BIG`),
  which until now was honoured for single-block bodies of 16 instructions
  only. One case is left alone on purpose: a function that calls nothing
  (a leaf) and is not tiny stays a function when its caller would still
  call something else, because apart it keeps its temporaries in the
  direct page. That rule comes from the corpus
  comparison (a 16 KB fill poured into `main` made `mode7/extbg` boot four
  frames later). `QBE_NO_AUTO_INLINE=1` turns the whole thing
  off. On the bench against PVSnesLib: `dist` 11,874,454 -> 9,455,574
  master cycles (-20 %: its inner function went into the loop, which
  stayed a leaf), `place` 6,460,006 -> 6,306,962, total -49.0 % -> -50.8 %;
  the static table does not move (1270). Validation: corpus identical on 86 examples; 24,400 program seeds
  (244,000 programs) and 5,000 expression seeds on new ranges, clean. The
  differential test now makes the programs and helpers of odd seeds
  `static` or `static inline`: with every function global, no generated
  program went through an inliner.
- **No `cmp #0` after an operation that set the flags, no store to a slot
  nobody reads** (compiler; issue #166): two more rules of the peephole,
  which the bench does not move (`place` stays at 6,460,006 master
  cycles). On the static table: 1324 -> 1270
  cycles (−35.9 % against PVSnesLib+opt), and `array_read` / `array_write`
  are wins again (47 against 60, 52 against 65): 32 of 34. Over the 20
  workloads: 49.0 % fewer cycles and 36.4 % less code than PVSnesLib.
- **A twentieth measured workload, `dist`** (devtools; issue #166): every
  point of one group against every point of another — a nested loop, two absolute values, a `static` function with
  one call site. 11,874,454 master cycles for 3,240 distances (3,665
  each; PVSnesLib 26,066,224), and a stack 12 bytes deeper than
  PVSnesLib's: the starting point for the steps that remain.
- **A value just stored is not loaded back, and an index stays in X**
  (compiler; issue #166, patterns 1, 2 and 4): a peephole over each
  function's emitted text removes, inside a straight line of code, the
  reload of a value just stored, a store overwritten before it is read, a
  load overwritten by the next, and `lda slot / tax` when X already holds
  that slot. An array index went from nine instructions to four
  (`lda / asl a / sta / tax`, once for all the accesses that use it).
  `place`: 7,325,978 -> 6,460,002 master cycles (−12.9 % since the issue
  was opened), 502 -> 478 bytes, 74 -> 66 instructions an iteration; the
  issue's other functions: `near` 37 -> 32 instructions, `sort` 95 -> 80,
  the 2D lookup 59 -> 51. Over the 19 workloads: 47.5 % fewer cycles and
  35.8 % less code than PVSnesLib.
- **A conditional over a near target is one branch** (compiler; issue
  #166, pattern 5): `bcc + / jmp @target / +` becomes `bcs @target` when
  the target is within reach of a relative branch — two bytes instead of
  five, 3 cycles less when the branch is taken. "Within reach" is an upper
  bound of the bytes in between, computed instruction by instruction; a
  wrong bound would be refused by the assembler, not miscompiled, and
  during development one was (an instruction sharing its line with a
  label was not counted: the link failed with "too large distance").
  `place`: 7,383,730 -> 7,325,978 master cycles, 523 -> 502 bytes; over
  the 19 workloads the code is 33.9 % smaller than PVSnesLib's (31.7 %
  before).
- **A plain array indexed is `lda.w sym,x`, not `lda.l sym,x`** (compiler;
  issue #166, pattern 3): a byte and a cycle less on every indexed access
  to a plain object, as scalars always had. `FAR` and `const` objects keep
  the long form, and so do accesses through a pointer. Small by itself
  (`place`: 7,417,820 -> 7,383,730 master cycles, 535 -> 523 bytes); the
  first of the steps the issue lists.
- **A nineteenth measured workload, `place`: a per-entity loop over
  parallel tables** (devtools; issue #166): 19 sprites from world to screen with an on-screen test, 200
  times. Today 7,417,820 master cycles (PVSnesLib 14,391,130) and 76
  instructions per iteration where 35 to 50 would do — the starting
  point of the work the issue asks for, and the gate that will catch a
  regression. `docs/craft/frame-budget.md` gains the advice that came
  with it: compute in 16 bits in a loop that
  runs per entity (8-bit arithmetic and `s8` are what cost; a `u8` table
  is no slower to index than a `u16` one).
- **`oamMetaDrawDyn` is assembly** (lib, `sprite_dynamic_meta`): the
  iterator that fills one dynamic-sprite entry per metasprite item and
  calls the draw routine of its size was compiled C. The dynamic
  metasprite example went from 77,656 to 55,364 master cycles of work a
  frame (PVSnesLib's twin: 44,332 — its iterator draws each item itself
  instead of calling a routine per item, which is the difference left).
- **The object engine copies an object twice per update where it copied
  it six times** (lib/contrib, `object`): `objWorkspace` moved from bank
  $00 to right behind the object pool, so `objCollidMap`,
  `objCollidMap1D`, `objCollidMapWithSlopes` and `objUpdateXY` work on it
  in place when it holds the object they are called for, instead of
  copying 60 bytes to its slot and 64 back. `games/mapandobjects` spent
  25,000 master cycles a frame on those copies and now spends 10,000
  (frame work 90,272 -> 75,209; PVSnesLib's twin 64,057); found by running
  the two SDKs' twins side by side (`devtools/twinbench`). For game code:
  `objWorkspace` is declared `FAR`. `objWorkspace.field` reads and costs
  as before; a pointer to it is a `FAR` pointer.
- **The library's per-frame calls, measured against PVSnesLib's for the
  first time, and brought level or ahead** (lib, devtools). The new
  `devtools/libbench` (`make bench-lib`) builds one scene with both SDKs
  and times each request on luna. Its first run had OpenSNES behind on
  seven rows of eight: pad read 3.5 times PVSnesLib's cost, `oamSetXY` 3.6
  times, text +83 %, sprite size +41 %, scroll +13 %, `oamSet` +9 %. Now:
  pad −10 %, scroll −30 %, `oamSet` −17 %, `oamSetXY` −1 %, sprite size
  −39 %, 2 KB DMA level, text −20 %, a whole frame of all of it −16 %
  (table in `docs/PERF.md`; CI refuses +10 % on a row). What changed:
  - `padHeld(pad)` and `padPressed(pad)` are also macros over the word
    the NMI handler filled (the functions remain: `(padHeld)(0)`, or its
    address). The handler already stores 0 for a port without a pad, which
    was all the functions added besides bounding the index — the macros do
    not bound it. `padReleased` is assembly.
  - `oamSet`, `oamSetX`, `oamSetY`, `oamSetXY`, `oamSetSize` are assembly
    over a table of masks (512 bytes, in the asset banks); `oamSet` built
    its mask with a shift loop, the others were compiled C.
  - `bgSetScroll`, `bgSetScrollX`, `bgSetScrollY` are assembly. A layer
    number of 4 or more is now ignored; it wrote past the arrays.
  - `textPrint` (and `textPrintAt`) writes a run of printable characters
    with the buffer position computed once; every character went through
    three calls and a 16-bit multiply.
  - `dmaCopyVram` no longer saves and restores the status register.
- **The compiler no longer emits what it computed for nothing** (compiler):
  QBE moves the address of `arr[j - 1]` to the top of a loop and copies it
  back beside each use; the originals and half of the copies were left
  without a use, and a backend with no register allocator emitted them
  all. In an insertion sort's inner loop 258 of 496 cycles were 32-bit
  index and address values stored and never read. Fixed in the pass itself
  (target-independent, a candidate for upstream QBE). Measured on luna
  against PVSnesLib: `sort` from +63 % to −7 %, `collide` from +13 % to
  −4 %, `physics` from −4 % to −20 %; the code of those functions is 10 to
  20 % smaller. Twenty-eight example ROMs change and render the same
  frames. A read whose result is never used is now removed (a `volatile`
  read is not).
- **A condition branches where it is decided** (compiler): `a && b` and
  `a || b` stored 0 or 1 on each side and tested the stored value again;
  the compare a block branched on was computed as 0 or 1 whenever the
  optimizer had scheduled anything after it; `x < 0` subtracted zero and
  corrected for an overflow that cannot happen; `p != end` on two pointers
  built a 0 or 1 and compared it with zero. Each side of a logical
  operator now jumps straight to its target, the compare is the last thing
  in its block and is fused with the branch, the sign test reads the sign,
  and a 32-bit equality is two compares and a skip. Measured on luna
  against PVSnesLib: `sort` from −7 % to −19 %, `collide` from −4 % to
  −12 %, `entities` from −30 % to −41 %, `physics` from −20 % to −27 %, the
  eighteen workloads together from −27 % to −30 %, and all eighteen are now
  faster. `mode7/extbg` builds its plane 16 frames sooner.
- **A global array is indexed with X** (compiler): `tab[i]` built its
  address in A (`clc` / `adc #tab` / `sta`), reloaded it, moved it to X and
  went through `$0000,x`; a store pushed its value around that. It is now
  `tax` / `lda.l tab,x`, the form the compiler already used for `FAR`
  arrays, for reads and writes of 8, 16 and 32 bits. Kept to indices that
  cannot be negative, or to a symbol with no offset. And a 16-bit value
  times a small constant whose product may pass 16 bits — `&nodes[k]` with
  a 6-byte element — is built inline instead of calling the 32-bit
  multiply (about 50 cycles for 250). Measured on luna against PVSnesLib:
  the eighteen workloads from −30 % to −38 %, their code from −18 % to
  −26 %; `sort` −37 %, `sieve` −47 %, `copy` −46 %, `physics` −43 %,
  `collide` −27 %, `list` −20 %. All eighteen are faster and none is
  larger. Ten examples boot one or two frames sooner, and
  `chips/sa1_starfield` now shows 164 different images in 200 frames
  where it showed 99.
- **A field through a pointer is indexed with X too** (compiler):
  `p->field` added the offset to the pointer in A, stored the sum,
  reloaded it and moved it to X; a store pushed its value around that.
  Every 8- and 16-bit access through an address held in a temporary is
  now `tax` / `lda.l $00000N,x`, with the field's offset in the operand,
  and X is kept from one access to the next when nothing else lies
  between them: `e->vx = v; e->vy = v;` loads X once. A 32-bit read
  through a pointer keeps its form (the full 24-bit pointer). Measured on
  luna against PVSnesLib: the eighteen workloads from −38 % to −40 %,
  `entities` −54 %, `copy` −51 %, `physics` −47 %; the static table of
  34 functions from 1637 to 1593 cycles (−17.4 % to −19.6 %), `struct_sum`
  now ahead of PVSnesLib.
- **Frames are smaller** (compiler): a local or a parameter that the
  optimizer turns into temporaries kept the bytes the front end had
  reserved for it, in every frame of every call — 2 to 4 bytes per
  variable. They are no longer reserved. Measured on luna: the deepest
  stack of the eighteen workloads is 6 to 34 bytes shallower (`calls`
  265 -> 231, `strings` 90 -> 76, `collide` 104 -> 82), and one, `long`, is
  now shallower than PVSnesLib's. No cycle and no byte of code changes
  beyond the frame-size constants: the 86 examples render the same frames
  at the same frame numbers.
- **A parameter is read where the caller pushed it** (compiler): a
  function that calls another began by copying each parameter into its
  own frame; only a function without calls read them in place. The
  argument area lies above the frame and survives the calls, so every
  function reads it directly now. And a value that never touches the
  stack — such a parameter, or a result consumed at once from A — no
  longer gets a slot: slots are assigned after those analyses, not before.
  Measured on luna: recursive `fib(17)` (`calls`) from −29 % to −37 %
  against PVSnesLib, its code from 96 to 80 bytes, its deepest stack from
  231 to 193 bytes (PVSnesLib: 159); the eighteen workloads −40.8 %, their
  code −27.5 %. The 86 examples render the same frames at the same frame
  numbers.
- **The value a function returns is not stored first** (compiler): a
  result produced by the last instruction of a block and returned at once
  went to a stack slot and came back; only a function without calls
  skipped that. Every function does now, and the slot is gone from the
  frame. Recursive `fib(17)` (`calls`) keeps one 2-byte slot per level:
  its deepest stack went 265 -> 231 -> 193 -> 159 bytes in three steps,
  level with PVSnesLib, for 42 % fewer cycles and 66 bytes of code against
  105. Seven example ROMs change and render the same frames.
- **An address or an index takes one word of frame** (compiler): a
  32-bit temporary of which only the low half is ever read kept two words
  on the stack, the second never written and never read. It takes one.
  Measured on luna against PVSnesLib: the deepest stack is level or
  shallower on 7 of the eighteen workloads (2 before: `sort`, `physics`,
  `collide`, `entities` and `state` join `long` and `calls`) and deeper by
  1 to 29 bytes on the other 11 (`grid` 84 -> 68, `collide` 78 -> 64). The
  86 examples render the same frames at the same frame numbers.
- **A static function called only directly does not set the accumulator
  width again** (compiler): every function opened with `rep #$20`, in
  case assembly called it in 8-bit mode. A function that is not exported
  and whose address is used nowhere can only be entered by a call the
  compiler made itself, in 16 bits: it leaves the instruction out, 3
  cycles and 2 bytes per call. An exported function, and any function
  used as a callback or stored in a table, keeps it: calling C from
  assembly is exactly what it was (`compiler/ABI.md`). The eighteen
  workloads −41.2 %, their code −28.3 %; 60 example ROMs change and
  render the same frames at the same frame numbers.
- **A function that calls nothing has no stack frame** (compiler, runtime):
  its temporaries live in the direct page, at `tcc__lf` (32 bytes at
  `$0080`), when they fit 16 words and it has no local array. No
  prologue, no epilogue, `lda.b` for `lda n,s`, nothing on the stack below
  the return address. It is safe because such a function cannot be
  re-entered on the same direct page: it calls nothing, and the NMI
  handler runs the code it calls on its own page, which now mirrors that
  block (160 bytes, 48 before); an IRQ handler is assembly. Measured on
  luna against PVSnesLib: the eighteen workloads from −41.2 % to −43.8 %,
  their code from −28.3 % to −30.4 %, and the deepest stack level or
  shallower on 16 of them (7 before; `grid` and `strings` remain). The
  static table of 34 functions goes from 1593 to 1380 cycles (−30.3 %):
  `array_read` 101 → 70, `array_write` 102 → 75, `array2d_read` 150 → 117,
  `struct_sum` 82 → 55, `loop_sum` 119 → 84. `mode7/extbg` boots 4 frames
  sooner; the 86 examples render the same frames.
- **A ROM carries the mouse, Super Scope and multitap readers only if it
  arms them** (runtime, lib): the NMI handler called the three by name,
  so every ROM linked them, 569 bytes. It now calls each through a pointer
  that `mouseInit()` and `scopeInit()` set before they set the device's
  flag. A ROM that only calls `consoleInit()` uses 1.9 KB of bank $00
  (2.4 KB the day before, 9.8 KB before the link kept only what is
  referenced; PVSnesLib: 2.0 KB). The
  86 examples render the same frames and play the same audio.
- **`(u >> 8) & 0xFF` on an unsigned value no longer emits its mask**
  (compiler): a consequence of the shift-width fix below; 71 example ROMs
  change by it and render the same frames.

### Fixed
- **A game with more than 32 KB of code was refused a ROM that works**
  (build, tools; issue #168): when bank $00 is full the linker places the
  next C functions and library routines in bank $01 and up — they are
  `SUPERFREE` sections reached by `jsl`, and nothing in them depends on
  their bank — but the post-link check then failed the build under 1024
  free bytes with "the next code section will not fit". That ratchet dates
  from the time a C-read const table had to live in bank $00; the data
  moved to the asset banks in v0.41 and the check stayed.
  `BANK0_FAIL_THRESHOLD` is now 0 by default (the knob stays for a
  project that wants its code bank watched); `opensnes-rom check` reports
  the free bytes of bank $00 and how much code is in the next banks;
  `make test-bank-spill`, in `make tests`, rebuilds four examples with bank
  $00 given no room and compares them frame for frame with the normal
  build; `KNOWN_LIMITATIONS.md`, the build page and the tool page said the
  old thing and are rewritten.
- **`audioLoadSample()` could time out on a valid sample** (lib, module
  `audio`): for a sample whose last index byte is 0 — 513 bytes, 769, any
  size of the form 256 k + 1 — the driver showed its end-of-stream mark
  only until it read a 0 on the CPU's port, and that 0 was already there.
  The mark lasted a few SPC700 cycles; the loader saw it or returned
  `AUDIO_ERR_TIMEOUT` according to the phase of its polling loop. The
  2026-10-03 fix had removed the hang for those sizes, not the race, and
  the test passed by phase — until a compiler step made that loop one cycle
  shorter per turn. The end is now a handshake in which each value one side
  waits for is held by the other until answered (the mark is `$FF`, or
  `$7F` when the last index byte is itself `$FF`). The library test loads
  513 and 512 bytes and was run with the loader compiled two ways.
- **A short branch could be one byte out of reach, and fail the link**
  (compiler; in `develop` for a day, never in a release): the pass that
  shortens conditionals did not count the branches it had already
  shortened earlier in the same function, so a backward branch judged at
  123 bytes was at 129. The assembler refuses such a branch ("too large
  distance") — a build failure, never wrong code. One program in 4,000 of
  the differential hunt hit it; the corpus did not.
- **`opensnes-sprite sheet --metasprite W H` on a sheet of several rows of
  metasprites** (tools; found by issue #165): the first block of each
  metasprite was computed by a formula that holds for a sheet of one row
  (or one column) only. On a sheet of two rows of 32x32 cells, every
  32x32 metasprite got tile 0; at `--size 16` the metasprites overlapped
  (the second began at tile 2 instead of 4). Each metasprite is now
  located in the sheet's grid. Sheets of one row or one column give the
  same output as before (the eleven and fourteen existing golden cases of
  `gfx4snes` and `opensnes-sprite` are unchanged); two new cases pin a
  two-row sheet.
- **The link-time guard against bank-blind reads did not see `static`
  objects** (tools, devtools): `opensnes-rom check` and
  `check_bank_reads.py` read a symbol's name up to its first dot, and a
  `static` object is `name.unit` — so a ROM reading a `static const`
  table of bank $07 through `lda.w` linked with "OK: no bank-blind C
  reads". Seen when a compiler change under test emitted exactly that for
  17 examples and the link accepted all of them (the picture comparison
  and two compiler checks caught it). Both tools read the whole name now;
  the corpus passes the stricter guard. If it fails your link after an
  update, the read it names is real.
- **Every sprite was drawn one line too high** (lib; found by issue #165).
  `oamSet()`, `oamSetY()`, `oamSetXY()`, the `oamSetFast` /
  `oamSetXYFast` macros and the dynamic sprite engine stored `y - 1`.
  The PPU does draw a sprite one scanline below its OAM `Y`, but it never
  outputs scanline 0, and the two cancel: OAM `Y` = 0 is the first
  visible line (SNESdev wiki, *Sprites*; measured on luna: an 8x8 sprite
  with `Y` = 0 covers lines 0-7, with `Y` = 255 lines 0-6). Only a
  background needs a correction, which `bgSetScroll()` has had since
  0.43 — and since then a sprite sat one line above a background
  scrolled to the same `y`: in `games/likemario` the character stood one
  line above the floor. The library now stores `y` as given, and
  `oamGetY()` returns the OAM byte. **Code to change**: a direct
  `oamMemory[id * 4 + 1]` write that subtracted 1 must stop (five
  examples did); a `y + 1` passed to `oamSet()` to line a sprite up with
  its background must stop too. 24 example baselines move by one line.
  `docs/hardware/OAM.md` has the arbiter's sentence and the history.
- **A newline, a tab, a quote, a backslash or a byte above 0x7E in a string
  literal gave wrong bytes** (compiler): the front end hands such a byte to
  the back end as an octal escape, and the back end converted only the
  terminating zero. The others were copied into the assembler's string,
  which reads `\0` as a zero and any other backslash as itself: `"\n"`
  became the three bytes 0, `1`, `2`, and `"\xF0"` a backslash and three
  digits — wrong, and longer than the C code counts. In the compiler since
  the fork. No example has such a literal (the 86 ROMs are unchanged);
  found while testing `strcmp` on bytes above 0x7F.
- **A `long` could lose its high half to its own truncated copy**
  (compiler): `a = 0 - v; j = a;` with `a` a long and `j` a `u8`, on a
  path that joins another — the two variables get two phis with the same
  arguments, one 32-bit and one 16-bit, and QBE's value numbering replaced
  one by the other without comparing their widths. Every later use of `a`
  then saw 16 bits (0 for 0xFFF80000). In the fork since its first commit;
  no example ROM changes by a byte with the fix. Found by the program
  differential test (seed 124152, in its gate with a hand-written
  function).
- **A bit-field chosen by a constant condition lost the conditional's
  type** (compiler): `b3 - (3 ? bf.b2 : (v2 * v3))` — the two branches
  have the common type `unsigned`, but with a condition the front end can
  fold, the chosen bit-field operand was kept as a bit-field and promoted
  again, to `int`, by the operator around it: the result was computed
  signed and sign-extended into a `long` (0xFFFFFF78 for 0x0000FF78,
  measured on luna; the same expression with a run-time condition was
  right). Also, `c ? bf.a : bf.b` with two bit-fields of the same type is
  now an `int`, as the standard has it and as `bf.a - bf.b` already was.
  In the front end since the fork. Found by the program differential test
  (seed 103247, in its gate with a hand-written function).
- **The high half of `(u32)w * 2..256` could be garbage** (compiler):
  the 32-bit multiply by a power of two up to 256, of a 16-bit value,
  loaded that value a second time for the high half — from its stack
  slot, while the store to that slot is skipped when the value's only use
  is the instruction that follows. The twin of a defect fixed on
  2026-05-22 in the shift path (`fix32Sin(64)` returned 0), left in the
  multiply. Reached when the optimizer hands the multiply a 16-bit
  temporary directly (a comparison's result scaled as a `long`); the
  operand is now loaded once. Found when such a value stopped getting a
  slot at all and the read became an internal error (seed 74144 of the
  program test, in its gate).
- **`(v >> 15) & 1` on a signed value lost its mask** (compiler): QBE's
  redundant-mask rule sized a shift at 32 bits, the width of a word
  upstream. Here a word is 16 bits, so `v >> 15` was held to be one bit
  wide whenever `v` had 16 bits or fewer — where bit 15 is the sign and the
  result is 0 or −1. `sa[(v >> 15) & 1]` wrote to `sa[-1]`;
  `((s16)(a & 0xFF00) >> 8) & 0xFF` kept its sign bits. In the compiler
  since the fork's first commit. No C source of the library or of the
  examples was affected (each compiles to the same code with the fix
  alone); found by the program differential test on a seed range it had
  never run (seed 54084, now in its gate).
- **`gsuDmaFullFrame()` with the screen off returned after a number of
  frames that depended on timing** (lib): called before
  `gsuSetupHdmaBlanking()` — the way `superfx_3d` loads its first frame,
  in force blank — its window was one line, 225, the line vertical blank
  and the NMI begin on, and it got through only when a poll landed between
  the start of that line and the NMI. A faster compiler moved
  `superfx_3d`'s boot from 17 to 38 frames without changing a byte of this
  code. With the screen off it now starts at once (frame 8).
- **A negative index off a `FAR` address read and wrote the next bank**
  (compiler): `(far_arr + 8)[j]` with `j = -1` was compiled to
  `lda.l far_arr+16,x`, which adds the low word of the index as an
  unsigned offset — bank $7F instead of $7E, for the read and for the
  write. Wrong since `FAR` exists (v0.39.0). The short forms are now kept
  only for an index known to be non-negative (an unsigned index, or a
  symbol with no offset, where a negative index is outside the object);
  the others add in 24 bits. No ROM of the corpus changes by a byte; three
  cells of the `b2_far_ram` fixture pin it.
- **An internal compiler error on a boolean compared again as a 32-bit
  value** (compiler): a 32-bit compare reads the high half of its first
  operand before the low one, but the backend counted it among the
  instructions that take that operand straight from A, and skipped the
  store of a 16-bit temporary that fed one. The slot-ownership check
  stopped the build instead of letting the compare read another value
  (seed 19645 of the program test, now in its gate). No ROM of the corpus
  changes by a byte.
- **`(y || K) && 1` could return `y != 0`** (compiler): QBE replaces a phi
  of 0 and 1 under a branch by the branch's condition, checking that both
  sides end in a jump but not that they jump to the phi's block. It folds
  a branch on a constant in the same pass, and the phi keeps its argument
  for the edge that just died. Found by the differential test on the first
  day the new branch pass produced that shape (no C program is known to
  reach it without that pass). Fixed in the inference (`copy.c`); seed
  14657 of the program test pins it.
- **Thirteen silent miscompilations, a compiler hang and an internal error,
  found by a new differential test** (compiler): `testing/difftest.py` compiles random
  integer expressions, runs them on luna and compares with C's rules for
  this target. Its first day:
  - constants were folded at 32 and 64 bits while `int` is 16 and `long`
    32: `-(4294967291UL) == 5` was 0, and `-22016 * 256U` or `512UL << 31`
    counted as nonzero in a condition;
  - `int a = 1; return a && 1;` — a function left with nothing but a
    constant choice — had no stack frame and overwrote its return address;
  - `y && x`, `0 || x` and `(bool)x` were false for a `long` whose low word
    is 0 (`0x00010000`), and for a far pointer to offset `$0000`;
  - `if ((s16)x)` and `(s16)x ? a : b` tested all 32 bits of `x`;
  - `5 && 7` evaluated to 7 and `0 || 9` to 9 in enum values, array sizes
    and initialisers;
  - the compiler never returned on `(s16)2141188073UL * x`.
  Then, on generated programs (`testing/difftest_stmt.py`: loops, arrays,
  structs, bit-fields, pointers, switch, calls to generated helpers):
  - a variable that saves another's value before it changes in a loop read
    the new value: `for (…) { prev = cur; cur += d; }` left `prev == cur`,
    a swap in a loop left both variables equal, a Fibonacci loop returned
    512 for 55;
  - `(c ? 1 : x) > y` on 32 bits could compare a neighbouring stack slot;
  - the compiler stopped with an internal error on `a[x & 7]` when `x` is
    a `long`;
  - `do { if (g) break; } while (++j < 3);` left a wrong value in `j`;
  - an initialiser that starts with implicit zeros — `int t[4] = { [2] = 7 };`,
    a struct whose first bit-fields are 0 — was emitted short, and every
    global initialised after it was read from the wrong place at startup;
  - in a function of more than 256 temporaries (a long game loop), the
    compiler's own tables stopped tracking without a word and a parameter
    could be read from a stack slot nobody had written. The limit is 2048
    and a function past it is now refused with a message;
  - `u32 f(u32 x) { return x ? 1 : (15 & x); }` returned garbage in its
    low half;
  - **floating point and `long long` compiled to wrong code without a
    word**: `a * 2.5f` was a 16-bit integer multiply of the low word,
    `long long a; a + 1` dropped its upper half. Both are now refused when
    a value of those types is computed at run time. Constants the compiler
    folds keep compiling: `(int)(1.5 * 256)`, `-2147483648`,
    `(int)((1ULL << 40) >> 36)`.
  Three example ROMs change (`sprite_swarm`, `rpg`, `mode7_flying`): their
  `main` has more than 256 temporaries, so the optimisations that stopped
  at that limit now reach its end and the code is shorter. They show the
  same frames (`diff_corpus` 86/86 MATCH). The other 83 are byte-identical. `if (long)` and `if (pointer)` compile to the same code as before.
- **`DECLARE_ANIM_CLIP` refuses more than 255 frames** (lib): the frame
  count went into the `u8` `AnimClip.len` through a cast, so a 256-frame
  clip had a length of 0 and `animPlay()` stopped the player, and a
  300-frame one played 44 frames — with no error. The macro now carries a
  `_Static_assert`; the refusal is pinned by a compile-must-fail fixture.
  The cost paragraph of `anim.h` gave 60-90 CPU cycles for `animTick()`,
  an estimate; measured on luna it is about 3,300 master cycles on a tick
  that does not advance (0.9 % of a frame) and about 7,000 on one that
  does.
- **`font2snes` refuses a PNG whose raw size overflows** (tools): stb_image
  computed the decoded size of a PNG in 32 bits and passed it on as an
  `int`; a 79-byte file declaring 45 x 7929880 pixels made it negative and
  the decoder asked for 16 EB. The allocator refused, so the tool only
  reported "out of memory"; the size is now checked and the file refused
  as corrupt. Found by the fuzzer; the input is replayed on every push.
- fix(compiler): two C sources of one project may define the same file-scope `static` (object or function): the symbol is emitted as `name.<source>` (`itable.main`), where it used to be a bare label that the linker refused as defined twice. The generated `res/<asset>.inc`, included from every file that draws the asset, needed it. The twenty manifests that read such a static by name use the suffixed form (`"score.main"`), the way `luna test` and the `.sym` now spell it.
- fix(tools): two gfx4snes map defects measured with a pixel oracle (decode
  `.pic` + `.pal` + `.map` and compare every pixel with the source). (1)
  A map entry took its palette bank from the tile's **first** pixel; index
  0 is the transparent colour of every bank, so a bank-2 tile that starts
  transparent was drawn with bank 0's colours (63 of its 64 pixels wrong).
  The bank now comes from the first opaque pixel, and a tile whose opaque
  pixels span two banks is refused. (2) `-a` (`--pal-rearrange`) rearranged
  the palette on the row-major image buffer while the tiles written out
  were converted before: the `.pal` moved, the `.pic` kept the old indices
  (191 of 256 pixels wrong on a three-bank image). The rearrangement now
  runs on the tile buffer. `examples/color/transparency` is the one `-a`
  user: its landscape decoded to the wrong colour on 51 056 of 52 509
  opaque pixels and to transparent on 4 835 more since the port — the
  picture looked like a landscape, in the wrong palette; image and WRAM
  baselines and its README screenshot are re-captured. PVSnesLib's
  gfx4snes has both defects (build-tools audit C, the two open questions).
- fix(lib): `objCollidObj`, `mapGetMetaTile`, `mapGetMetaTilesProp`,
  `profileColorStart`, `dsp1SetCamera` and `dsp1Raster` reach the
  compiler's scratch registers direct-page-relative, as compiled C does.
  They used absolute or long addressing, which from an `nmiSet()` callback
  — where the direct page points at the NMI's own register copy — wrote
  the main thread's `tcc__r0` / `tcc__r9` through the `$7E` mirror: a
  collision test or a profiler bar in a callback could corrupt the value
  the interrupted code was computing (library audit l.21). `nmiSet()`'s
  header now says what a callback may call; `textLoadFont*` warn that
  their absolute DMA writes land in WRAM under the callback's data bank.
- ci(devtools): the commit lint exempts the release merge titled
  `release: vX.Y.Z`, the title the release workflow prescribes; the Lint
  run on `main` was red after the v0.47.0 and v0.48.0 merges for that
  subject alone (plus, on 2026-10-05, two earlier subjects already on
  `develop`).

## [0.48.0] — 2026-10-05

The last 0.x before 1.0. Every name that 1.0 renames or removes still
compiles here, with a deprecation warning that says the replacement (the
`### Deprecated` list below; `docs/UPGRADING.md` has the full table and
`make check-upgrade SRC=<folder>` lists what a project must change,
including every `hdmaEnable` / `hdmaDisable` call, whose argument becomes
a channel number at 1.0). The silent-defect campaign of the 1.0 freeze
landed its fixes here:
SNESMOD's key-off, queue and init, the offset-per-tile scroll, the object
engine's bounds and free list, SRAM saves from ROM bank 0, the audio pan
at centre, gfx4snes's tile-count silences, tmx2snes's wrong maps, and the
Mode 7 example maps they had let through. Every link now checks the ROM
header and the data-init terminator; every coverage pass checks the
header against luna's view. luna v1.32.0.

### Added
- chore(devtools): **`make hooks`** installs the `commit-msg` and `pre-push`
  git hooks of `scripts/githooks/`: the first refuses a message that
  `devtools/lint_commits.py` would fail (new `--message-file` mode), the
  second lints the pushed range as the Lint workflow does. Two subjects
  with the type and scope swapped (`tools(build): …`) reached `develop` in
  two days with the lint running only in CI, after the push (2026-10-05).
- feat(devtools): **`make check-upgrade SRC=<folder>`** lists, in a
  project's sources, every name 1.0 removes with its replacement and
  every `hdmaEnable` / `hdmaDisable` / `mode7SetScale` / `mode7Transform`
  call (the ones that keep their name and change meaning). The list of
  names is read from the SDK headers, so it cannot lag them. On
  `examples/hdma/hdma_wave` as of v0.47.0: four hits; on today's: none.
- test(luna-test): **`make hardware-preflight`** replays the 23 ROMs of the
  real-console protocol (`docs/HARDWARE_VERIFICATION.md`) on luna from
  pseudo-random RAM (three seeds) and under PAL, and checks every VRAM DMA
  byte lands in blank — the two cheapest ways a ROM green on luna's
  defaults fails on a console. It reads the protocol's table like
  `make hardware-kit`, so the kit and the preflight cannot drift apart.
  First run: 23 of 23 rows ready (`ROWS=1-7` for the gate rows).
- feat(lib,build): **a Super FX game can save.** `USE_SRAM := 1` with
  `USE_SUPERFX := 1` was refused by the build; it now declares a battery
  (cartridge type `$15`) and the `sram` module reads and writes the GSU's
  Game Pak RAM, which is what such a cartridge keeps (there is no separate
  save chip). The capacity comes from `$FFBD` (`GSU_RAM_KB`), offsets count
  from `$70:0000`, and the game chooses a region its framebuffers do not
  use (`sramSaveOffset` / `sramLoadOffset`). The RAM is shared with the
  GSU: the module clears RAN for the transfer and puts SCMR back through
  `gsu_scmr_live`, so a save in the middle of a job works. Tested on the GSU
  fixture — save and read back idle, then during a cached job that still
  ends with its results; without the hand-over the read-back is wrong and
  luna counts 8 GSU bus violations — and across a power cycle
  (`f_gsu_save_write.toml`, `g_gsu_save_read.toml`). This answers luna's
  question of 2026-10-02 and closes the Super FX runtime chantier.
- feat(build): **`GSU_BANK` links the Super FX program at its real ROM
  address.** Until now a `.sfx` was assembled at 0 and placed by the linker
  where it fitted, so only position-independent GSU code was right: an
  absolute jump or a table of the program read through `ROMB` / `GETB`
  pointed elsewhere. `GSU_BANK := n` in the Makefile assembles the program
  at `$8000` and `GSU_SECTION` (new macro, `templates/assets.inc`; an
  `ASSET_SECTION` when `GSU_BANK` is unset) forces it to `$n:8000`, where
  the GSU reads it. The generated `.sfx.h` keeps offsets, so `gsuCall()`
  and `gsuStartCached()` do not change. One `.sfx` per ROM in that mode.
  The GSU fixture is built this way and gains `rom_job` (table read and
  absolute jump): `$3CA5`; the same binary placed elsewhere returns 0.
  This closes the last part of the Super FX runtime's phase F.
- feat(lib): **`oamDrawMetasprite(id, x, y, frame, &style, flip)`** replaces
  `oamDrawMeta()` (7 arguments) and `oamDrawMetaFlip()` (11) (API decision
  on principle 4, shape chosen by the owner). A `MetaspriteStyle`, usually
  `static const`, holds what does not change between frames — base tile,
  palette, OBJ size, and for a mirrored draw the piece size and the box —
  while the frame (what `animTickMeta()` returns), the position and
  `OBJ_FLIPX` / `OBJ_FLIPY` are given at each call. The two old names are
  deprecated until 1.0. **It also fixes the mirrored draw of 32-pixel
  pieces:** `oamDrawMetaFlip()` assumes a piece is 16 pixels when large and
  8 when small whatever the OBJSEL mode; the style carries `pieceSize`
  (fixture: a 32-pixel piece in a 64-wide box lands at x + 32, the old
  form puts it at x + 48). Cost measured and written in `docs/PERF.md`:
  about 2,000 master cycles per call, 0.6 % of a frame. `metasprite` and
  `aseprite_pipeline` are migrated with identical images. Twelve WRAM
  streams are re-captured: `sprite.c` grew by `$341` bytes and what moved
  in RAM is ROM addresses (checked byte by byte on `basics/random` — the
  compiler's scratch register `tcc__r9` at one frame — and on `likemario` —
  the dynamic engine's `dynamic_flush_hook` pointer).
- feat(lib): **`dsp1SetCamera(const Dsp1Camera *)`** replaces
  `dsp1Parameter()` and its seven positional arguments (API decision on
  principle 4, more than five arguments). `Dsp1Camera` holds the command's
  seven inputs under the manual's names (`x`, `y`, `z`, `lfe`, `les`,
  `aas`, `azs`): a fixed view is one `static const`, a moving camera is one
  struct whose position and heading the game changes. The struct is the
  command's 14 bytes in order, so the assembly sends it as it lies.
  `dsp1Parameter()` is deprecated and stays until 1.0; the DSP-1 fixture
  checks the two give the same four output words (18/18). `dsp1_cube` and
  `dsp1_ground` are migrated with identical images; their two WRAM streams
  are re-captured (the camera variables of `dsp1_ground` are now one struct,
  and the call parks a pointer in the direct page).
- feat(tools): **smconv reads compressed Impulse Tracker samples.** IT 2.14
  and IT 2.15 compression, 8-bit and 16-bit, are decoded (bit 2 of the
  sample's `Cvt` selects IT 2.15, as OpenMPT and Schism Tracker read it), so
  a module saved with "compress samples" no longer has to be re-saved. The
  decoder is a port of modlib's (Mukunda Johnson, MIT — `ATTRIBUTION.md`).
  The golden test converts a real IT 2.14 file (`reflection.it`, whose
  decoded PCM matches modlib's reference byte for byte) and compressed
  twins of `pollen8.it` made by a test-only encoder, which must give the
  committed soundbank; IT 2.15, 16-bit and multi-block samples are covered
  by those round trips only.
- feat(build): **`ROM_REGION`** (`ntsc` default, `pal`, `jp`) — the header's
  country byte (`$FFD9`: `$01`, `$02`, `$00`; fullsnes, snesdev-wiki). It
  was `$01` on every ROM, so a European game had no way to declare itself
  PAL. Default builds are byte-identical (89/89 ROMs compared).
- test(luna-test): **a PAL pass on the games** — `make test-pal` replays the
  six scripted manifests of tetris, breakout, likemario, shmup_1942 and rpg
  at 50 Hz on the NTSC-built ROMs, with `region = "pal"` in the
  manifest (an import cartridge on a PAL console) and `stat78 = $13`
  asserted so a 60 Hz run fails: 6/6. The manifests are derived from the
  NTSC ones at run time. `ROM_REGION=pal` itself is checked on one game:
  tetris built as a PAL cartridge is PAL for luna with nothing forced and
  passes its manifest. Last item of action 39.
- feat(examples,docs): **`backgrounds/mode6` test card (B)** for a question no
  reference answers: does bit 3 of a hi-res horizontal offset (8 half-pixels,
  inside a 16-wide tile) move the column? luna and ares say half a tile,
  Mesen2 drops it (luna's report of 2026-10-02). The card puts 8 on every odd
  column and nothing else; `backgrounds_mode6_card.toml` pins the table, the
  README explains the divergence, and the hardware protocol gains row 23
  (a photo of the card on a console).
- feat(examples): **`backgrounds/mode6`** — a hi-res 4bpp layer with
  offset-per-tile: Mode 6 reads the table like Mode 2 (an H row, a V row),
  with 16-half-pixel columns; A moves the wave from the vertical row to the
  horizontal one. One-half-pixel stripes built at run time. Its manifest pins
  both rows in VRAM, both screens and BG3VOFS. Last mode gap of action 39.
- feat(examples): **`backgrounds/mode4`** — a 256-colour layer with
  offset-per-tile: Mode 4's single row of words, each vertical (bit 15) or
  horizontal; A switches the wave from one to the other. 8bpp tiles built
  at run time. Its manifest pins the words in VRAM and BG3VOFS.
- test(luna-test): **an animated example must animate** — `luna_runner.py`
  refuses a capture, and fails a baseline, whose capture points
  (`frames = [a, b]`) are all the same frame; captures are staged, so a
  refused one no longer overwrites the baseline PNGs.
- feat(lib): **`mode7SetExtBg(on)`** — Mode 7 EXTBG (SETINI bit 6): BG2
  shows the same plane with bit 7 of each pixel as its priority, a second
  layer around the sprites. Composed through the SETINI shadow the
  `videoSet*` setters share.
- feat(examples): **`mode7/extbg`** — a sprite rolls over a floor and
  behind pillars drawn in one Mode 7 plane, split by bit 7; A toggles
  EXTBG. Plane built at run time in a `FAR` buffer. Manifest pins SETINI,
  TM, the 1:1 matrix and the scroll.
- feat(examples): **`color/pseudo_hires`** — a 50 % blend of two layers
  without colour math: SETINI bit 3 puts the sub screen on the even columns
  of a 512-pixel line and the main screen on the odd ones (snesdev-wiki,
  anomie; checked in luna's native output). Press A to toggle; tiles built
  at run time, no asset. Its manifest pins SETINI, the screen designations
  and the scroll.

### Deprecated

- **The 47 names below build and warn in this release and are removed at
  1.0** (`hdmaEnable` / `hdmaDisable` come back at 1.0 taking a channel
  number). The clang pre-pass reports each use; a build without clang
  reports nothing, so compare against this list before upgrading. Every
  replacement exists in this release.

  | Deprecated | Header | Use instead |
  |---|---|---|
  | `audioUpdate` | `audio.h` | it does nothing |
  | `colorMathEnable` | `colormath.h` | `colorMathSetLayers` |
  | `COLORMATH_BG1` | `colormath.h` | `LAYER_BG1` |
  | `COLORMATH_BG2` | `colormath.h` | `LAYER_BG2` |
  | `COLORMATH_BG3` | `colormath.h` | `LAYER_BG3` |
  | `COLORMATH_BG4` | `colormath.h` | `LAYER_BG4` |
  | `COLORMATH_OBJ` | `colormath.h` | `LAYER_OBJ` |
  | `consoleInitEx` | `console.h` | `consoleInit` |
  | `getRegion` | `console.h` | `isPAL` |
  | `rand` | `console.h` | `rngNext` |
  | `srand` | `console.h` | `rngSeed` |
  | `dmaCopyVramBank` | `dma.h` | dmaCopyVram() takes the bank from the source pointer |
  | `dmaCopyCGramBank` | `dma.h` | dmaCopyCGram() takes the bank from the source pointer |
  | `dsp1Parameter` | `dsp1.h` | `dsp1SetCamera` |
  | `dsp1Present` | `dsp1.h` | `dsp1IsPresent` |
  | `hdmaSetupBank` | `hdma.h` | hdmaSetup() takes the bank from the table pointer |
  | `hdmaEnable` | `hdma.h` | `hdmaEnableMask` |
  | `hdmaDisable` | `hdma.h` | `hdmaDisableMask` |
  | `padRaw` | `input.h` | `padHeld` |
  | `nmiSetBank` | `interrupt.h` | nmiSet() takes the bank from the function pointer |
  | `irqSetBank` | `interrupt.h` | irqSet() takes the bank from the handler pointer |
  | `LzssDecodeVram` | `lzss.h` | `lzssDecodeVram` |
  | `ease_in_quad` | `math.h` | `easeInQuad` |
  | `ease_out_quad` | `math.h` | `easeOutQuad` |
  | `mode7SetPivot` | `mode7.h` | `mode7SetCenter` |
  | `mosaicEnable` | `mosaic.h` | `mosaicSetLayers` |
  | `MOSAIC_BG1` | `mosaic.h` | `LAYER_BG1` |
  | `MOSAIC_BG2` | `mosaic.h` | `LAYER_BG2` |
  | `MOSAIC_BG3` | `mosaic.h` | `LAYER_BG3` |
  | `MOSAIC_BG4` | `mosaic.h` | `LAYER_BG4` |
  | `profileGetFrameCount` | `profile.h` | `getFrameCount` |
  | `BGMODE_MODE0` | `registers.h` | `BG_MODE0` |
  | `BGMODE_MODE1` | `registers.h` | `BG_MODE1` |
  | `BGMODE_MODE2` | `registers.h` | `BG_MODE2` |
  | `BGMODE_MODE3` | `registers.h` | `BG_MODE3` |
  | `BGMODE_MODE7` | `registers.h` | `BG_MODE7` |
  | `sa1Init` | `sa1.h` | `sa1IsReady` |
  | `snesmodSetSoundTable` | `snesmod.h` | no SDK call starts a stream |
  | `snesmodAllocateSoundRegion` | `snesmod.h` | no SDK call starts a stream |
  | `oamDrawMeta` | `sprite.h` | `oamDrawMetasprite` |
  | `oamDrawMetaFlip` | `sprite.h` | `oamDrawMetasprite` |
  | `NAME` | `types.h` | use ... |
  | `WINDOW_BG1` | `window.h` | `LAYER_BG1` |
  | `WINDOW_BG2` | `window.h` | `LAYER_BG2` |
  | `WINDOW_BG3` | `window.h` | `LAYER_BG3` |
  | `WINDOW_BG4` | `window.h` | `LAYER_BG4` |
  | `WINDOW_OBJ` | `window.h` | `LAYER_OBJ` |

### Fixed
- fix(tools): tmx2snes refuses a rotated tile (Tiled's diagonal flip,
  dropped until now), a tile id above 1024 (masked onto another tile with
  `& 0x03FF`) and a map with more than one tileset (the `.b16` and the ids
  came from the first only) — three maps that converted silently to a
  wrong one (build audit S15). Three refusal cases in the golden suite.
- fix(lib): the object engine's five slot-taking functions (`objCollidObj`,
  `objCollidMap`, `objCollidMap1D`, `objCollidMapWithSlopes`, `objUpdateXY`)
  return at once on a slot index of 80 or more (`OB_MAX`). Before, the
  index was scaled by 64 and the routine worked on whatever lies past the
  pool — the engine's own state: slot 106's `xvel` is the free-list head,
  and `objCollidMap1D(106)` under friction zeroed it, after which `objNew`
  handed out slot 0 again (library audit B l.24; libtest `r_obj_oob_idx`,
  red on the previous code).
- docs(lib): `collideTileEx()` documented a 0 return off the map while the
  code has returned 1 (a wall) since the v1 fix, like `collideTile()`;
  `collideRectTile()` now says its bottom edge is unbounded and what to do
  about it; `object.h` says what an out-of-range index does and that the
  handle's id byte wraps after 255 creations; `map.h` says that `mapLoad` copies 4096 bytes of
  metatile definitions whatever the file holds (the tail of the buffer is
  the ROM that follows a 126-byte `.t16`).
- docs: `PHILOSOPHY.md` no longer puts a code span inside a quoted phrase
  (the doc-render job failed on it from the moment the page joined the
  Doxygen input, 2026-10-04); `make lint-cppcheck` skips the QBE backend
  scan when the submodule is not checked out instead of printing an error.
- docs: `scrolling.md` no longer claims a scroll write "takes effect from
  the next scanline" — the references hold no such sentence; it says what
  HDMA relies on, a value written in HBlank is in force for the next line
  (documentation audit PF11).
- test(luna-test): the `backgrounds_mode4` and `backgrounds_mode6`
  manifests take their first delta from the booted scene (an empty
  checkpoint at frame 60), not from power-on RAM (testing audit T9).
- fix(build): **an SA-1 cartridge declares a battery only when it saves.**
  Every SA-1 ROM carried `$FFD6 = $35` (SA-1 + RAM + battery) and a fixed
  `$FFD8 = $05`, whatever `USE_SRAM` said, so emulators kept a `.srm` for
  games that never save. The type is `$34` (SA-1 + RAM) and `$35` only with
  `USE_SRAM := 1` (snesdev-wiki ROM header, `$x4` / `$x5`); the BW-RAM size
  is the new knob `SA1_BWRAM_SIZE` (default 5 = 32 KB, unchanged) on
  `docs/tools/build.md` (build-tools audit S13, chips audit PF9).
- docs(lib): `hdma.h` says that `gsuSetupHdmaBlanking()` takes HDMA channel
  1 on a Super FX build, and what `hdmaIrisWipe()` costs (about 2.15 M
  master clocks for a radius of 80, plus one VBlank wait on the first
  call) — library audit rows 31 and PF5.
- docs(lib): header claims corrected after the library audit (D2, D3, D9,
  D11, D13). The colour-math 50 % example put BG2 on both screens and
  enabled math on BG2 (math applies to main-screen layers: BG1 main, BG2
  sub, math on BG1); `colorMathSetHalf()` says where the halving is not
  applied (transparent sub pixel, forced-black main — fullsnes CGADSUB);
  `bgSetMapPtr()`'s base is a multiple of 0x400 **words** (2 KB), not
  "1KB"; the scene `init` hook runs on every push, not once; the DMA
  budget note replaces "2,200 CPU cycles" by the VBlank's ~49 000 master
  clocks at 8 per byte; the mosaic examples use `mosaicSetLayers()`
  instead of the deprecated call; the stale `oamSet` cost figure and the
  fix32Sin cycle count give way to `docs/PERF.md`; the `AUDIO_PITCH_C3/4/5`
  comments were one octave off their names; `DSP1_FIX_FROM_T` floors
  rather than truncates.
- docs(examples): six comments and README lines taught bugs that are fixed
  or never existed — the pre-A6 "hdmaSetup assumes bank $00" (window,
  parallax_scroll), "strings spill to bank 1 = garbage" (shmup_1942, ended
  by #127.3), a "compiler quirk" with separate `u16` coordinates
  (two_players), and a cost figure of an earlier `oamSet` (shmup_1942,
  superscope). `make lint-docs` now refuses those motifs in `examples/`
  (anchor 14; examples audit PF4).
- docs(lib,examples): three claims corrected. `AUDIO_RELEASE_*` are the
  ADSR2 **sustain rate**, not a release: the S-DSP's release is fixed on
  key-off (fullsnes, snesdev-wiki Errata; library audit D1).
  `gsuLaunch()` said the ROM-side work "waits" for the end of a job: the NMI
  callback is picked up once by the first ROM NMI after it, and an H/V-timer
  IRQ raised during the job is acknowledged and dropped (crt0; chips audit).
  `games/likemario` claimed the compiler's `>>` is a logical shift: cc65816
  shifts signed values arithmetically (pinned by `test_signed_ops.c`), and
  `asr8()` is a readability helper, not a workaround (examples audit).
- docs(lib): `collideTile()` / `collideTileEx()` say that off the map to the
  left, the top or the right they return 1, "off the map is a wall" (the
  code since the v1 fix; the header said 0), and that the bottom edge is not
  bounded (library audit D7, row 26).
- fix(examples): **`games/mode7_flying` and `games/mode7_racing` showed
  wrong Mode 7 tiles.** Their 1024×1024 maps had 379 and 406 distinct 8×8
  tiles for a map that addresses 256, and gfx4snes wrapped the index modulo
  256 without a word (caught by the new refusal above): 123 and 150 map
  entries pointed at the wrong tile since the examples were written. The
  generators now paint on the tile grid (the flying terrain's river and
  pads; the whole track, from the same centre path): 33 and 15 distinct
  tiles, the same scenes, and the class maps follow.
- fix(tools): **gfx4snes refuses what it used to truncate silently**: more
  than 1024 distinct BG tiles (the 10-bit tile field carried into the
  palette bits), more than 256 Mode 7 tiles (one byte per map entry), and —
  for sprite and font sheets, converted without a map — a 2bpp/4bpp tile
  whose pixels come from two palette banks (the planes keep the low bits
  only: index 4 under 2bpp drew colour 0). Three generated fixtures pin the
  refusals in the golden run (build-tools audit S7, S8, S12).
- fix(lib): **`objNew()` refuses a type of 64 or more** (`OB_TYPE_MAX`) and
  returns 0; such a type indexed past the type tables and called whatever
  followed them. libtest `r_obj_type64` (library audit, row 24).
- fix(lib): **`sramSave()` from a source in ROM bank $00.** The fast path
  took every bank-$00 pointer for the WRAM mirror and copied `$7E:xxxx`
  instead; a source at or above `$2000` (a const in the code bank, the
  header) is now read with its real bank. libtest `r_sram_rom0` saves four
  bytes of the header's title (library audit, row 22).
- fix(lib): **`AUDIO_PAN_CENTER` is an exact centre.** The crossfade weighed
  pan by `pan / 15` and `(15 - pan) / 15`, so position 8 gave L = 7/15 and
  R = 8/15 of the volume (59 / 67 for 127); the right weight now skips the
  middle step of 16 (0 hard left, 8 half and half, 15 hard right), the
  constants do not change (library audit, row 20).
- docs(lib,examples): **the SNESMOD module volume is 0-255, not 0-127.**
  `snesmodSetModuleVolume()` passes the byte to the driver as is, which
  starts a module at 255; measured on luna (`luna diff --audio`,
  `snesmod_music`): 127 halves the level, 255 leaves it unchanged, 63 leaves
  a quarter. `snesmod.h`, `docs/tutorials/audio.md` and the `snesmod_music`
  README said 0-127, and the example's volume variable started at 127 so the
  first L press jumped from 255 to 117 (rag-partner, reading the SNESMOD
  source; library audit D12). The effect volume stays 0-127: our wrapper
  reduces it to the driver's nibble.
- docs: `fix32Sin()` / `fix32Cos()` carry the NMI warning of `fix32Mul()`:
  they write the same result scratch, so a call from an `nmiSet()` callback
  corrupts a main-thread multiply in flight (library audit).- docs: `fix32Lerp()`'s caveat said the multiply "may lose precision" near
  the range limit; the real failure is `b - a` wrapping when a and b have
  opposite signs and the span reaches 32768.0, and the note now says so
  with the two-multiply form to use instead (library audit).
- test(compiler): the cproc upstream-suite ratchet lists the three expected
  outputs the library audit's front-end fixes changed (`struct-copy.c`,
  `local-init.c`, `builtin-va-copy+aarch64.c`: 4-byte copies and zeroing
  emitted as `l`, the fork's 32-bit long). The sanitizer CI job had been
  red on them since `c3952a1e`; `make test-toolchain-suites` is green.
- fix(examples): **`games/tetris` no longer writes VRAM outside VBlank.**
  `renderFlush()` scanned 28 per-row dirty flags to coalesce the BG1 rows;
  the scan cost about 48 scanlines between two DMAs, so on every locked
  piece the BG1 transfer (1 280 bytes) left VBlank and landed on lines
  16-24 — unseen because the bytes were the same (examples audit, luna
  `--dma-trace`). The dirty rows are now a span kept at marking time and
  flushed in one DMA; `state_tetris.toml` soft-drops a piece to its lock
  and asserts `unsafe_writes = 0` (the ROM before the fix fails it).
- docs: `OamDynamicConfig` says only `vramLarge = 0x0000` / `vramSmall =
  0x1000` are honoured (OBJSEL's name base and the tile tables are fixed);
  `objKill()` says not to kill another object from an update callback
  (the loop has read its link); `hdmaWaveStop()` says the wave's offsets
  are absolute (library audit, rows 4, 11, 9).
- docs: `mode7SetAngle()` / `mode7Rotate()` / `mode7Transform()` warn that
  the PPU multiplier they use is M7A/M7B, to be used in VBlank (snesdev-wiki,
  "Multiplication"); `profileScanlineStart()` says its SLHV latch sets the
  flag the Super Scope reads as a shot; `animPlay()` says an `ANIM_ONCE`
  clip called every frame replays when it ends; `hdmaIrisWipe()` says it
  owns the window registers while it runs; `collideTile()`'s comment named
  a function that does not exist; the iris's "HDMA init at the start of
  VBlank" comment is corrected to the start of the frame (library audit,
  rows 12, 23, 25, 16, 26; documentation audit).
- fix(examples): **`basics/scene_stack` redraws its title when the counter
  pops back to it.** `init` runs once per push and not on resume (the
  scene contract), so the title stayed hidden behind the counter's last
  screen while the README promised the return to the title (examples
  audit). The counter sets a flag before popping; the title redraws on its
  first update, and the manifest counts the redraw.
- fix(lib): **`UNFIX_ROUND()` overflowed from 127.5**: `x + 128` was a
  16-bit sum; it is taken on 32 bits (library audit, row 27).
  **`gsuPresentInit()` refuses buffers past the first 64 KB of Game Pak
  RAM**: its DMA reads them at `$70:0000` with a 16-bit source, so on a
  128 KB board a buffer above 64 KB was read from the wrong place (chips
  audit, S4).
- fix(lib): **`hdmaWaveStop()` hands the layer back to its scroll.** The
  wave table writes absolute offsets over `bgSetScroll()`'s value, and the
  stop wrote 0: a scrolled layer was left at 0. It marks the layer's scroll
  dirty, so the NMI rewrites it from the shadows at the next VBlank
  (library audit, row 9).
- fix(lib): **`audioLoadSample()` of a sample whose size is 1 modulo 256
  (513, 2817, …) hung the driver.** The end-of-stream handshake parked the
  port at 0 and waited for the driver to mirror it; when the last index
  byte was 0 its echo passed for the mirror, the next command went out
  while the driver still waited for the 0, and both sides hung
  (`AUDIO_ERR_TIMEOUT`, sample never registered). The driver now says
  "stream over" with `$FF` first. libtest loads a 513-byte sample
  (library audit, row 28).
- docs: **`GETTING_STARTED.md` names Python** — every link runs Python
  post-link checks, and the page said `make` was enough — and the first
  thing to see on screen is "TEXT MODULE TEST", not "Hello World!";
  `opensnes doctor` checks for `python3`; **`opensnes run` finds the luna
  GUI** that `install-luna.sh` puts in the SDK tree (it only searched the
  PATH). `hdmaEnableMask()`'s doc said the channel starts on the next
  frame; it runs from the next HBlank, `hdmaSetup()` having initialised
  what the hardware only initialises at the start of a frame (anomie-regs)
  (documentation audit).
- fix(templates,examples): **the SA-1 program section is pinned to ROM
  bank 0.** The SA-1's reset vector is 16-bit, so the program must sit in
  bank 0; `.sa1_boot` was `SUPERFREE`, and a program too big for bank 0's
  free space landed at `$01:8000` with no error — the SA-1 never booted
  and only `sa1IsReady()` said so (chips audit, S3).
- fix(lib): **a 17th `snesmodLoadEffect()` returns `0xFF`** and loads
  nothing: it returned 16, which `snesmodPlayEffect()` masks to four bits
  and played as effect 0 (library audit, row 29).
- fix(lib): **`setMode()` keeps the flag bits of its `mode` argument.** The
  header allows `setMode(BG_MODE1 | BG3_MODE1_PRIORITY_HIGH, 0)`; the
  priority bit was masked off with the mode (library audit, row 13).
- fix(lib): **`colorMathInit()` clears the fixed colour.** It wrote 0 to
  COLDATA, which selects no plane and changes nothing; it writes `$E0`
  (all planes, value 0) (library audit, row 14).
- fix(lib): **`windowCentered()` and `windowSplit()` at the edges.** A width
  of 1 gave right < left (an empty window) and an odd width lost a pixel;
  `windowSplit(0)` left a one-pixel window 1. A width of 0 and a split at
  0 now give an empty window on purpose (library audit, row 15).
- fix(lib): **`apuUpload()` with a size of 0 sends nothing.** It sent one
  byte before testing the end, so 0 meant 65 536 bytes (library audit,
  row 18).
- fix(lib): **`audioSetVoiceVolume()` clamps to 0-127.** The DSP's voice
  volumes are signed: 128 and above inverted the phase (library audit,
  row 19).
- fix(lib): **`apuWaitBoot()` is bounded and `audioInit()` returns
  `AUDIO_ERR_TIMEOUT` as its header promised.** Called when the IPL is no
  longer running (a driver already is), the wait for `$AA` / `$BB` never
  ended and the CPU hung. It gives up after about seven frames and returns
  1; `audioInit()` returns the timeout. libtest vector `r_apu_boot_again`
  (library audit, row 17). Five audio hashes re-captured: the poll loop
  costs a few cycles per iteration before the IPL answers, so the upload
  starts a few samples later; `luna diff --audio` before/after: `MATCH`,
  0.00 to 0.19 % per window, first sample within 2.
- fix(lib): **`hdmaIrisWipe()`, `hdmaBrightnessGradient()` and
  `hdmaColorGradient()` called again while they run** only move the
  channel's table pointer, read at the next frame. They set the channel up
  again, which resets its address and line counter and restarts the table
  at the next HBlank: for the rest of that frame the bottom of the screen
  showed the top of the table (luna, `hdma_helpers` frame 150; library
  audit, row 2).
- fix(lib): **the dynamic sprite engine's VRAM queue is bounded.** It holds
  128 entries and the NMI drains seven a frame; the index advanced without
  a bound, so more than 128 pending refreshes overwrote the engine's own
  state, index included. A full queue now leaves the sprite's refresh flag
  set and tries again next frame (library audit, row 6).
- fix(tools): **`sa1_patch` keeps the header checksum right.** Patching
  the map mode byte to `$23` added 3 to the ROM's byte sum; every SA-1 ROM
  shipped with a checksum off by 3 (luna and most emulators check only
  that the two fields are complements, a console or a strict tool sees
  it). The pair is corrected by the difference (build audit, S6).
- fix(tools): **`smconv` fails on a module with more than 8 channels or
  too big for SPC RAM** (it printed "error" and exited 0 with a truncated
  soundbank); **`wav2brr` warns, with or without `-v`, about a source
  above 32 kHz**, and says what happens: the DSP plays it at 32 kHz, so it
  comes out lower and slower (the old `-v`-only note said
  "higher-pitched") (build audit, S9, S10).
- fix(compiler): **the preprocessor runs with `-undef -nostdinc`.** The
  host's predefined macros (`__x86_64__`, `__aarch64__`, `__linux__`) made
  the same source give a different ROM on each build machine, and the
  host's `<stdint.h>` was read with cproc's sizes: `int32_t` came out 2
  bytes, `int64_t` 4, without a word (build audit, S2). A `#include
  <stdint.h>` now fails at the preprocessor; the fixed-width types are
  `snes/types.h`'s.
- fix(build): **`ROM_BANKS` is bounded per mapping** (LoROM 8-126, HiROM,
  SA-1 and Super FX 8-64, DSP-1 8-32). Past those the linker placed data
  in memory the cartridge does not map as ROM — a string at `$7E:8000`
  (WRAM) on a 127-bank LoROM, `.rodata` at `$40:0000` (BW-RAM) on a 65-bank
  SA-1, a HiROM label past bank `$7F` — and the build stayed green, the
  text just vanished (build audit, S1). `GSU_RAM_KB` must be 32, 64 or 128
  (`48` declared 32 KB, a typo gave a Python traceback and `$FFBD = 0`).
- fix(build): **a changed `GSU_BANK` reassembles the GSU program**, and
  the data-init objects and the soundbank object rebuild when the project
  configuration changes: `make GSU_BANK=2` on a tree built with 1 moved
  the section but kept a program that set `ROMB` to 1, and `make
  USE_HIROM=1` after a LoROM build gave a 256 KB LoROM ROM (build audit,
  S3, S4).
- fix(lib): **the map was drawn one line too low since 2026-09-12.** The
  VOFS change of that day added a `y - 1` in `mapVblank`, but the map
  module's offset already carried one (PVSnesLib's `clc / sbc`, `dec a`):
  BG1 received `y - 2`. luna read BG1's vertical scroll at 1022 where BG2
  to BG4 read 1023. Four images re-captured (`map_scroll`, `tiled`,
  `slope_collision`, `mapandobjects`): each new image is the old one moved
  up one line (99.8 to 100 % of the pixels).
- fix(lib): **`oamHide()` and `oamClear()` park sprites at X = 257, not
  256.** The PPU counts an OBJ at X = 256 as X = 0 for its per-line range
  and time tests (anomie-regs, "Drawing the Sprites"): a hidden 32- or
  64-pixel sprite still took one of the 32 slots and its tiles on lines
  0-47, which could starve the real sprites there. The dynamic engine
  always hid at 257. Nothing changes on screen; every WRAM stream moves
  (the OAM shadow byte).
- fix(lib): **`gsuLaunch()` and `gsuStartCached()` drop CFGR's MS0 (fast
  multiply) bit**, which fullsnes says must be zero in 21 MHz mode — the
  mode both select. `gsu_cfgr = $A0` is still accepted; the bit is masked
  (the GSU fixture asks `$A0` and luna reads `$80` back).
- fix(lib): **`gsuSetupHdmaBlanking()` with a band of 0 lines.** A top band
  of 0 wrote a count of 0 as the table's first entry, which ends an HDMA
  table: the channel did nothing and `gsuDmaFullFrame()` transferred the
  whole frame on visible lines (luna `--dma-trace`: 1 844 726 of
  2 326 528 VRAM bytes outside blank with `(0, 80)`). A band of 0 has no
  entry now, a band of 128 or more takes two, counts are clamped at 224.
  The GSU fixture reads the table for `(0, 80)`.
- fix(lib): **`consoleInit()` latches the H/V counters before seeding the
  RNG.** Read unlatched, OPHCT and OPVCT were 0 and the seed was STAT78
  alone: the same `rngNext()` sequence at every boot. `basics/random`'s
  image re-captured (a different layout from a different seed).
- fix(lib): **`fixLerp()` over a difference of 128.0 or more.** `b - a` was
  taken on 16 bits with bit 15 as its sign: `fixLerp(FIX(-64), FIX(64),
  128)` gave -128.0 instead of 0. The difference is read over 17 bits
  (overflow flag). `fix32Lerp()` (inline, `fixed32.h`) has the same shape
  on 33 bits and is not changed here.
- fix(compiler): **four silent miscompilations in cproc, all on common
  idioms**, found by the pre-1.0 hunting campaign and reproduced on luna. `++` / `--` on
  a `FAR` object read bank $7E and wrote bank $00 (`fcount = 10;
  fcount++; ++fcount;` gave 10, and a byte landed in `$00:2000-$7FFF`, the
  hardware registers); the same store dropped `volat` on a volatile. A
  whole-struct copy with a 4-aligned member copied two of its four bytes,
  and `= {0}` on a `u32` array or a struct with an `s32` left the upper
  halves unwritten: both used upstream's chunk table, where a QBE word is
  4 bytes (here it is 2). A bit-field of a `FAR` object, or of const data
  read through a pointer, was read in bank $00. None of the four occurs in
  the examples, the library or the fixtures (IR scan). **Struct assignment
  (`a = b;`) now works** for bank-$00 and ROM objects — it was refused by
  accident (halfword ops the backend has no lowering for) — and is refused
  on purpose for a `FAR` object on either side; **struct returns by value
  are refused on purpose** (they compiled to a copy of zeros once the
  accident was gone). New runtime fixture `devtools/compiler-tests/runtime/
  d_quals` (16 cells on luna); `struct_assign` moves from the refusal pins
  to a positive check. Every example matches its previous build frame for
  frame (`diff_corpus` 89/89).
- fix(lib): **`snesmodInit()` leaves NMITIMEN as it found it.** It ended on
  `$81`, so an H or V timer IRQ enabled before the audio driver was loaded
  stopped firing, silently. It now restores the lib's software copy of the
  register. `libtest_snesmod`: 0 IRQs in the 10 frames after the call
  before, 10 after.
- fix(lib): **`snesmodProcess()` no longer latches the H/V counters, waits
  its real five scanlines, and the SNESMOD command queue cannot wrap.** With
  several commands queued the wait loop read OPVCT once per turn (a
  read-twice register): the budget ran out in two or three lines, OPVCT's
  read pointer stayed shifted for the next reader, and the latch flag was
  left set, which `crt0` takes for a Super Scope shot. An 86th queued command
  wrapped the 256-byte queue and the driver stopped answering. The wait now
  counts H-blank edges (`$4212` bit 6), a command that does not fit is
  dropped, the stray `cli` in `QueueMessage` / `snesmodInit` is gone and
  `snesmodGetPosition()` reads until two reads agree; commands with no
  parameter queue 0 in their unused bytes instead of what a scratch variable
  held. Found by rag-partner
  reading the upstream driver; measured and pinned by `libtest_snesmod`
  (before: latch flag `$40`, 3 lines, depth 44 after 100 sends, never
  drained; after: 0, 6, 255, drained in 40 frames).
- fix(tools): **smconv crashed on a module with a compressed sample.** It
  printed "unsupported compressed samples", kept a NULL buffer with the
  declared length and segfaulted in the BRR encoder (exit 139). Compressed
  samples are decoded now, and a corrupt stream (block past the end of the
  file, a bit width the format does not have, a length the file cannot
  hold) ends in `sample '<name>': corrupt compressed data (block N)`, exit
  1 and no output file.
- fix(runtime,lib): **offset-per-tile was off since 2026-09-12** — the NMI
  wrote BG3's VOFS as `y - 1` like any displayed layer, but in Modes 2, 4
  and 6 BG3 is the offset table and VOFS selects its rows (snesdev-wiki,
  *Offset-per-tile*): `bgSetScroll(2, 0, 0)` read rows 31 and 0, all
  zeros, and `backgrounds/mode2`'s bands went flat. `setMode` now records
  whether the mode uses offset-per-tile (`bg3_opt`, a crt0 sysvar) and
  re-syncs BG3's scroll; the NMI writes BG3's VOFS raw in those modes. The
  flat picture had been re-captured as `mode2`'s baseline at both of its
  capture points; `diff_corpus`: `mode2` is the only example that changes.

### Changed
- docs(lib): `math.h` says that `fixMul` returns 16 bits and wraps past
  ±128 (`fixMul(FIX(20), FIX(20))` reads −112.0), pointing to `fix32Mul`;
  `dsp1.h` describes the DSP1/DSP1A `Distance` bug the DSP1B fixed
  (inverted interpolation at odd table positions, read from bsnes by the
  corpus) instead of saying nobody says what it was, and gives the two
  cartridge types `USE_DSP1` sets; `sram.asm` and `hdr_superfx.asm` lose
  two banners that contradicted the code under them (SA-1 saves refused,
  extended header filled with $FF); `ROADMAP.md` describes the `superfx`
  module as it is and lists `dsp1` (chips audit PF7, PF8; library audit
  l.30).
- docs: `HARDWARE_VERIFICATION.md` gains row 24, `chips/superfx_game_skeleton`
  (presentation, code cache and SNESMOD together on the cart), says that
  the FXPak runs the DSP-1 only with the DSP ROM dumps in its system
  folder, and names the two save paths no row covers yet (SA-1 BW-RAM,
  Super FX Game Pak RAM) (chips audit PF10). `make hardware-kit` collects
  24 ROMs.
- build(devtools): every link runs `symmap.py --check-data-init`: the
  `DataInitEnd` label must close the `.data_init` section, or initialised
  globals past the terminator would boot with whatever WRAM held. Reading
  wlalink (`_compare_sections`) and relinking `print_string` with
  `data_init_end.o` first, in the middle and last showed that the object
  order never decided this — appended sections are sorted by size, largest
  first, and the 5-byte terminator is smaller than any record; the
  limitations page said "MUST be linked last, no separate check" (E PF9).
- docs: seven green entries of `KNOWN_LIMITATIONS.md` now name the test
  that pins them (vertical scroll -1, data-init terminator, SA-1 SIWP
  polarity, chips under luna, `int`/`long` sizes, 4-byte pointers, the
  HiROM header size), and `devtools/compiler-tests/cases/type_sizes.c`
  pins every type size with a `_Static_assert` (docs audit PF9).
- test(luna-test): `baselines.json` re-captured under the pinned luna
  (v1.32.0): the 89 frame hashes are unchanged, the `luna_version` and
  `rom_sha256` fields no longer say v1.21.0 for 58 entries (testing audit
  PF10, rec 12).
- test(luna-test): the eight input manifests that only asserted a
  direction (`increased` / `changed`) now also assert the measured value
  at every checkpoint and the image at the end of the script (`fbhash`):
  map_scroll, collision_demo, aim_target, tiled, likemario, perspective,
  dynamic_map, random (testing audit T7 and T10).
- docs: `MIGRATING_FROM_PVSNESLIB.md` gains "What does not exist": every
  PVSnesLib header compared name by name against ours, the absent names
  sorted into renamed, decided against (`printf`, scores, pixel plotting,
  `WaitNVBlank`, the FPS counter) and assumed gaps (a single-colour palette
  write, `oamGetX/Y`) (library audit rec 13).
- docs(devtools): the doc sentinel checks the header → tutorial map of
  `docs/README.md` (anchor 15: every public header has a row, every header
  and tutorial named exists; the page called the table "generated" while
  nothing produced it) and reads `CLAUDE.md` for the examples count
  (docs audit rec 8).
- test(luna-test): `make test-manifests` replays the SNESMOD stop, pause
  and fade manifests at sixteen press phases (`phase_sweep.py`, every input
  checkpoint and the asserted frame shifted by 0..15 frames). The key-off
  defect of 2026-09-26 failed 8 to 10 of 161 press frames swept by hand;
  the sweep did not stay in the suite (testing audit T4).
- test(devtools): the fx fixture now arms a V-timer IRQ **before**
  `snesmodInit` and counts it through ten frames of `snesmodProcess` (one
  per frame, `r_irq_mod`), reads STAT78 right after the driver's call (the
  counter-latch flag the Super Scope code takes for a shot stays clear,
  `r_mod_latch`), and asserts NMITIMEN and VTIME on luna's view — the
  irq + SNESMOD combination the testing audit found untested (T5). The
  10-03 defects (`snesmodInit` dropping an armed timer, the driver's
  `$2137` latch) would fail it.
- test(luna-test): `luna_runner.py --coverage` fails an example whose ROM
  header does not cover the file (the `$FFD7` size byte below the ROM
  length) or whose checksum complement does not match, from the `rom`
  block luna already returns (build audit rec 5). luna's `checksum_valid`
  did not re-sum the ROM (a changed byte stayed valid — `OPEN_luna.md`,
  2026-10-05); luna's develop added `rom.checksum_computed` the same day
  and the pass compares the header to it when the field is present.
- tools: `opensnes doctor` checks every binary the examples may call
  (`wla-superfx`, `wla-spc700`, `sa1_patch`, `wav2brr`, `font2snes`,
  `tmx2snes` joined the list) and says whether clang is there for the
  deprecation pre-pass; gfx4snes's help described `-z` with `-b`'s text and
  gave `-Y` the long name `--meta-width` (now `--meta-height`); the HiROM
  header's cartridge-type comment and the wav2brr README's section example
  (`ASSET_SECTION`, not a `superfree` section) are current (build-tools
  audit PF10).- docs: the public limitations page and the roadmap date their entries
  instead of naming internal chantier codes (documentation audit PF7).
- test(luna-test): the fourteen self-animating examples that had a single
  image capture point (`backgrounds/mode0`, `basics/fix32_orbit`,
  `basics/timer`, the three Super FX and SA-1 demos, `color/pseudo_hires`,
  `games/shmup_1942`, `games/tetris`, `mode7/extbg`,
  `scrolling/mixed_scroll`, `sprites/aseprite_pipeline`,
  `sprites/dynamic_sprite`, `text/scroll_message`) are captured at frames
  200 and 400, so an animation that freezes after boot no longer passes
  (testing audit T6).
- build: `GSU_BANK=0` is refused (bank 0 holds the code and the header);
  `ROM_NAME` is checked — 21 printable ASCII characters at most, no `/`,
  `&` or `\` (a longer name was cut, UTF-8 went into the header, the sed
  broke); the graphics and soundbank conversions depend on the config
  stamp, so a change of `SPRITE_SIZE` or `SOUNDBANK_BANK` regenerates
  them; slot 0 of the LoROM memory map is named "ROM" and `GSU_SECTION`
  uses the name — the WLA warning "SLOT number 0, but also a SLOT with
  starting address 0" on every Super FX link is gone (build-tools audit
  PF8, PF9, S14). The soundbank conversion has one target: with the `.asm`
  and `.h` as two targets of one rule, a parallel make ran `smconv` twice
  and the second run emptied the `.bnk` the first assembly was reading.
- docs: `PHILOSOPHY.md` and `docs/BENCHMARK.md` join the Doxygen site
  (`ROADMAP.md` does not: its section labels and links to `compiler/*.md`
  collide with Doxygen); two tutorials no longer quote `BANKS 7-1` for the
  asset range (`ROM_BANKS - 1` down to 1 since 2026-09-24); CLAUDE.md
  names the two validation pillars as `testing.md` does; the reviewer
  agent no longer says `audio.asm` is skip-marked (documentation and
  governance audits).
- test(devtools): the Super FX fixture runs a fifth job through
  `gsuLaunch()` (the CPU parked in WRAM, 34 frames counted by the NMI blob)
  and presents the buffer with `gsuPresentInit()` / `gsuPresent()` /
  `gsuPresentWait()`: the manifest asserts the flags, the flipped
  `gsu_scbr` and the six result bytes landed in VRAM. No ROM exercised
  that path under the harness before (chips audit PF5).
- test(luna-test): `rom_coverage.py` fails locally when a public function is
  executed only by the firmware-gated ROMs and is missing from
  `executed_only_with_firmware.txt` — CI has no firmware and would call it
  never-executed (develop went red that way for five pushes on
  `dsp1SetCamera`; testing audit rec 7).
- build: a build without clang no longer hides the deprecations. When the
  clang pre-pass is absent, `make/common.mk` runs `check_upgrade.py -q` on
  each source it compiles and prints the deprecated names it finds
  (documentation audit, the one red item left after `UPGRADING.md` and
  `make check-upgrade`). `check_upgrade.py` gains `-q` (hits only).
- test(luna-test): the nineteen input-driven manifests (`movement_*`,
  `state_*`) assert that every VRAM DMA of their run lands in blank
  (`[asserts.dma] unsafe_writes = 0`): `vram_dma_blank.py` only sees the
  boot path, so what a button press triggers was ungated (testing audit T8,
  examples audit PF2); all nineteen pass. `nmi_budget.py` gates the VBlank
  work the handler hands to hooks — `tilemapFlush` (17 652 master clocks, a
  full tilemap redraw), `oamDynamicNmiFlush` and `oamVramQueueUpdate` —
  from their own measured references, and a row can name the manifest
  whose input drives the measurement (library audit PF2).
- ci: a push to `develop` keeps its CI verdict — `cancel-in-progress` now
  applies to PR and branch runs only (37 of 78 develop runs between
  09-27 and 10-03 were cancelled by the next push; testing audit PF2).
  `wram_regress.py` says why a stream was skipped (no coprocessor firmware
  vs cross-arch-fragile); `manifest.toml` points at the probe manifests
  that exist (`mouse.toml`, `mouse_sensitivity.toml`, `superscope.toml`).
- build: `make lint-asm-abi` also checks `lib/contrib` (the object engine's
  18 public functions were outside the ASM/C stack-offset gate; library
  audit PF6). Green on first run.
- build: `scripts/install-luna.sh` explains a missing binary. luna keeps the
  binaries of its five newest releases only (its rule since 2026-10-03), so
  a tag of this SDK older than v0.47.0 can no longer download the luna it
  pins; on a 404 the script now says so and gives the command to build luna
  from its tag, instead of a bare download error.
- chore(runtime): the SA-1 boot stub also sets CBWE (`$2227`, the SA-1's
  own BW-RAM write enable), as the Nintendo manual asks. Not a fix: the
  protection holds only while SBWE and CBWE are both clear (ares
  `bwram.cpp`, from Kirby's Dream Land 3) and crt0 sets SBWE, so the SA-1's
  writes already went through — the chips audit's S6 is withdrawn. The SA-1
  SRAM fixture now proves the coprocessor's write to the save memory
  (`r_sa1_bw`).
- test(luna-test): **luna pinned at v1.32.0** (`luna diff --audio`, the two
  clearer `region` messages). `docs/tools/luna.md` regenerated. The three
  audio-comparison runs of our request were replayed on the published
  binary: half-volume module `DIFF` at 75.93 %, same ROM `MATCH`, scripted
  `snesmod_sfx` `MATCH`. `.claude/rules/testing.md` now asks every commit
  that re-captures `baselines/audio.json` to quote `luna diff --audio`
  between the build before and the one after.
- refactor(lib,docs): **`mode7SetPivot()` is deprecated in favour of
  `mode7SetCenter()`** (owner decision, completing D5). It writes the same
  two registers from two `u8`; the tutorial said it took screen coordinates
  and computed centre and scroll, which the code never did. `mode7.md` now
  gives the rule instead: the centre shows on screen at (centre − scroll),
  so a rotation around the middle of the screen wants
  `mode7SetCenter(scrollX + 128, scrollY + 112)` (formula: anomie-regs,
  M7X; snesdev-wiki, Mode 7 transform, chunk `bf5cb2a48a63c1aa`).
- **BREAKING** refactor(lib): **twelve internal variables leave the public
  headers** (API decision D4, last part): the ten `lkup*` VRAM lookup
  tables of the dynamic sprite engine (`sprite.h`; only the engine's
  assembly reads them) and the `gsuPresent()` diagnostics `gsu_pres_frames`
  / `gsu_pres_last` (`superfx.h`). No example and no page used them; a
  project that did declares them `extern` itself. Five Super FX variables
  that the same list would have removed **stay public**: `gsu_stop_irqs`,
  `gsu_owns_cart`, `gsu_prog_bank`, `gsu_prog_addr` and `gsu_scmr_live` are
  the documented contract for code that starts a GSU job by itself
  (`docs/tutorials/superfx.md`).
- docs: `PHILOSOPHY.md`, principle 4 — a struct is asked of a new function
  with more than **five** arguments, not three (API decision).
- docs: **`WaitForVBlank()` keeps its name** (API decision D2). The one
  function of the library with a capital first letter stays as it is — it
  is the name every PVSnesLib port arrives with — and `PHILOSOPHY.md`, the
  migration guide and `console.h` now say it is the deliberate exception.
- refactor(lib,examples,docs): **`hdmaEnableMask()` / `hdmaDisableMask()`
  replace `hdmaEnable()` / `hdmaDisable()`** (API decision D1, first of two
  steps). The pair took a bit mask in a header where every other function
  takes a channel number, and the repository called it in fourteen
  spellings. The new names say what the argument is; the old ones are the
  same entry points, deprecated, and every call in the examples, the docs
  and the fixtures is migrated. **At 1.0 `hdmaEnable(channel)` comes back
  taking a channel number**: a call left as `hdmaEnable(0x40)` will then
  mean something else, which is what the warning is for.
- refactor(lib,docs): **the dead API is deprecated** (API decision on dead
  API). `audioUpdate()` (does nothing), `consoleInitEx()` (ignores its
  argument, is `consoleInit()`), `snesmodSetSoundTable()` and
  `snesmodAllocateSoundRegion()` (prepare a stream that no SDK call can
  start) build and warn, and go at 1.0. `padRaw()` is deprecated in favour
  of `padHeld()` rather than renamed: the NMI handler replaces any word that
  is not a joypad's by 0 before either reads it, so the two return the same
  value and a new name would have been a third spelling of it.
  `MIGRATING_FROM_PVSNESLIB.md` no longer offers it as the raw read.
- refactor(lib,examples,docs): **the duplicate names are deprecated** (API
  decision D5). `getRegion()` gives way to `isPAL()` (the same value since
  v0.44), `profileGetFrameCount()` to `getFrameCount()` (the same counter),
  `BGMODE_MODE0/1/2/3/7` to `BG_MODE0`-`BG_MODE7`, and the layer bits
  `WINDOW_BG1`-`WINDOW_OBJ`, `COLORMATH_BG1`-`COLORMATH_OBJ`,
  `MOSAIC_BG1`-`MOSAIC_BG4` to `LAYER_BG1`-`LAYER_OBJ`: one set of layer
  names for `setMainScreen`, `windowEnable`, `colorMathSetLayers` and
  `mosaicSetLayers`. What only one module has keeps its name
  (`WINDOW_MATH`, `WINDOW_ALL`, `COLORMATH_BACKDROP`, `COLORMATH_ALL`,
  `MOSAIC_BG_ALL`), and `TM_*` stays as the register's bit names. Old names
  build and warn; they go at 1.0. A deprecated constant is a macro, so the
  warning comes from `#pragma clang deprecated` in the header, read by the
  clang pre-pass (`-Wno-error=deprecated-pragma` in `make/common.mk`); the
  library itself is linted without that allowance, so it cannot use one.
  Three doc fixes ride along: `mode7SetPivot()` was described as taking
  screen coordinates when it writes the same two registers as
  `mode7SetCenter()` from two `u8`; `docs/tutorials/graphics.md` called
  `setMode()` with one argument; `VBlankCallback` and `VoidFn` now say they
  are the same type.
- **BREAKING** refactor(lib): **no lib variable with an unprefixed name is
  exported any more, and the header functions that needed them are no longer
  `inline`** (API decision D4). `cursor_x` / `cursor_y`, `cgwsel` / `cgadsub`,
  `force_blanked` / `current_brightness`, `sine_table`, `ease_quad_table`,
  `hdma_wave_speed`, `mosaic_size` / `mosaic_bg_mask` and the raw `scope_*`
  words leave the public headers (and take their module's prefix where they
  had none: a game defining `sine_table` or `cursor_x` collided with the lib
  at link time, as `sa1_starfield` nearly did). `fixSin`, `fixCos`,
  `textSetPos`, `setScreenOn`, `setScreenOff`, `getBrightness`,
  `colorMathInit`, `colorMathSetLayers`, `colorMathDisable`, `mosaicInit`,
  `hdmaWaveSetSpeed`, `scopeCalibrate`, `scopeSetHoldDelay` are ordinary
  functions. Cost: `fixSin` / `fixCos`, the only ones called per frame, are in
  assembly and a call costs about 96 master cycles more than the inlined
  lookup did (`backgrounds/mode2`, 32 calls a frame: 17.60 % to 18.46 % of the
  frame; `docs/PERF.md`). Read state through the getters (`textGetX()`,
  `getBrightness()`, `mosaicGetSize()`...).
- refactor(lib): **`easeInQuad()` / `easeOutQuad()`** (API decision D3) replace
  `ease_in_quad()` / `ease_out_quad()`, which stay as deprecated aliases until
  1.0. `sqrt16`, `atan2_8` and `mul16` keep their names.
- **BREAKING** refactor(lib): **the object engine's exported globals are
  gone** (API decision D4). `objgetid` becomes `objGetCurrentId()`,
  `objtokill = 1;` becomes `objKillCurrent();`, and `objptr` was already the
  return value of `objGetPointer()`. Assembly reads `obj_current_id`,
  `obj_kill_flag`, `obj_ptr`.
- **BREAKING** refactor(lib): **the map camera is read with
  `mapGetCameraX()` / `mapGetCameraY()`; the exported globals `x_pos` and
  `y_pos` are gone** (API decision D4, the one row no alias could fix after
  the freeze: a public header must not claim names a game wants for itself).
  Replace `x_pos` by `mapGetCameraX()` and `y_pos` by `mapGetCameraY()`;
  assembly reads `map_cam_x` / `map_cam_y`. Five examples, two manifests and
  the map and object tutorials migrated.
- test(luna-test): **luna v1.31.0.** `luna test` manifests take
  `region = "pal"` (the documented name of `force_region`, still accepted)
  and `--report json` echoes it. `make test-pal` uses `region`. `make tests`
  and `make test-pal` green, no baseline moved.
- test(luna-test): **luna v1.30.4.** Only its MCP server changes (the
  fields Claude Code 2.1.287 sends); emulation is v1.30.3's. `make tests`
  green, no baseline moved.
- test(luna-test): **luna v1.30.3.** Its one fix, a save for Super FX
  cartridges with a battery, changes nothing in our ROMs: our Super FX header
  says `$13`, no battery. `make tests` green, no baseline moved.
- **BREAKING** fix(lib): **`mode7SetScale(0x0100)` is now 1:1**, as its
  documentation always said. `mode7SetAngle()` wrote a matrix of half the
  scale, so `0x0200` was 1:1 and `0x0100` magnified twice, and
  `mode7Init()` + `mode7SetAngle(0)` turned the identity into ×2. The scale
  is doubled before the multiply now (valid up to `0x3FFF`);
  `mode7Transform(deg, 100)` is 1:1 too. **Migration**: halve the scales
  you pass (`0x0200` → `0x0100`); code that relied on the default scale
  after `mode7Init()` and wants the old ×2 view sets `mode7SetScale(0x0080,
  0x0080)`. The four examples that use it were migrated, pixel-identical
  (`diff_corpus`). `mode7Init`'s doc now also says it leaves the view on
  plane row `$180`.

## [0.47.0] — 2026-10-02

The Super FX release. A game can now run while the GSU works: code runs
from RAM (`RAM_CODE_SIZE`, `RAM_CODE_SECTION`, C `RAM_CODE`), jobs run from
the GSU's code cache while the CPU keeps the ROM, a GSU program can have
several entry points (`<name>.sfx.h`, `gsuCall`), and finished frames are
double-buffered and moved to VRAM by the NMI (`gsuPresent`). The new
`chips/superfx_game_skeleton` plays a 60 fps game loop with music while the
GSU renders at 30. Checking that pipeline with luna found `superfx_3d`
losing a third of its framebuffer to a silent VRAM failure; every example
is now held to no VRAM DMA outside blank. Also a `tile` module for tiles
made at run time, and luna v1.30.2.

### Added
- feat(lib): **`tile` module — tiles made at run time.**
  `tileEncode2bpp()`, `tileEncode4bpp()`, `tileEncode8bpp()` turn 64 colour
  indices (one byte per pixel, row by row) into the planar tile the PPU
  reads. Four examples (`mode2`, `game_skeleton`, `panel_hud`,
  `sprite_swarm`) carried the same 4bpp loop as their own copy; they use the
  module now, with the same frames. The encoder is asm: ~47 000 master
  cycles a tile against ~310 000 for the C loop (luna profile). The lib
  fixture checks the three depths and one hand-derived vector.
- feat(lib): **Super FX frames presented by the NMI, double-buffered**
  (superfx runtime chantier, phase D). `gsuPresentInit(vram_a, vram_b,
  flags)` sets up two framebuffers in Game Pak RAM and two char blocks in
  VRAM for `gsu_scmr`'s height and depth; `gsuPresent()` queues the frame a
  job just drew and switches `gsu_scbr` to the other buffer. The NMI moves
  the queued frame to VRAM with what is left of each VBlank — measured from
  the V counter, extended into the top letterbox — taking Game Pak RAM from
  the GSU for each piece (SCMR RAN, Nintendo manual Book II 5.3), and swaps
  BG1's char base only once the whole frame has landed. A 16 KB frame moves
  in two VBlanks with a 40 + 40 letterbox, one with 84 + 4.
  `GSU_PRESENT_ON_LAG_FRAMES` lets a game that never touches VRAM outside
  the NMI have frames move on lag frames too. `gsuSetupBitmapTilemap()`
  follows `gsu_scmr`'s height (128, 160, 192 lines), `gsuStartCached()`
  sets R8 like `gsuLaunch()`, and `gsuCacheLoad()` is asm (the C loop took
  a third of a frame).
- feat(examples): **`chips/superfx_game_skeleton`** — a crosshair steered at
  60 fps, and SNESMOD music, while the GSU renders the cube from its code
  cache at 30, frames presented by `gsuPresent()`. Its manifest proves the
  game never skips a frame during GSU work and that the music plays (luna
  audio RMS); the audio oracle hashes its WAV.
- test(luna-test): **`vram_dma_blank.py`** in `make tests`: every example's
  VRAM DMA lands in blank or force blank (luna's `[asserts.dma]
  unsafe_writes = 0`, one generated manifest per example; 85/85 clean), and
  `gsuPresent`'s frames move whole, into alternating blocks, with every
  BG12NBA swap after a complete frame (luna `--dma-trace`, `--trace-writes`).
- feat(build,lib): **GSU programs with several entry points.** The build
  writes `<name>.sfx.h` next to each `.sfx.bin`: one `#define` per global
  label, its offset in the binary (`gsu_job.sfx`'s `mul_job` becomes
  `GSU_JOB_MUL_JOB`). `gsuCall(entry)` launches at one of them (from ROM,
  like `gsuLaunch()`), `gsuStartCached(entry)` from the cache; arguments go
  in `REG_GSU_Rn`. The GSU fixture runs a multiplication entry both ways.
- feat(build): **code that runs from RAM.** `RAM_CODE_SIZE := N` in a
  Makefile opens a window of N bytes at the top of WRAM bank `$7E`; assembly
  written in `RAM_CODE_SECTION "name"` is stored in ROM bank 1, linked at its
  `$7E` address and copied there by crt0 at boot. It is what a game needs to
  keep running while a Super FX job owns the ROM: the GSU fixture waits on a
  ROM-resident job from the window (33 frames, no bus violation; the same
  loop in ROM loses the CPU). Checked on LoROM, HiROM, SA-1 and FastROM.
  **C functions too** (2026-09-29): `RAM_CODE` (`__ramcode`, a function
  specifier in cproc; QBE emits the window section, with an assembler
  `.FAIL` naming the function when the project has no window). The GSU
  fixture's fourth job waits in C from RAM, 0 bus violations; the same
  function without `RAM_CODE` counts 49 585. `gsu_owns_cart` and `REG_CFGR`
  are now in `superfx.h`.
  `symmap.py` no longer counts wlalink's `RAM_USAGE_*` markers as bank-$00
  ROM (a RAM section at the top of `$7E` read as a full bank $00).

### Changed
- test(luna-test): **luna v1.30.2.** Its `--jobs` keeps manifests chained by
  a battery file in order, so the five power-cycle manifests (SRAM, SA-1
  BW-RAM) are back in `manifests/`, in the one parallel batch; the serial
  `power_cycle/` pass is gone. `[asserts.dma]` no longer stops at a million
  trace events, so `vram_dma_blank.py` checks the Super FX examples over
  the same 200 frames as the rest. No baseline moved.
- refactor(runtime,lib): **the Super FX interrupt entries and `gsuLaunch`'s
  wait loop live in the RAM code window** (a Super FX build reserves 256
  bytes for the SDK on top of `RAM_CODE_SIZE`). They were position-
  independent blobs copied by hand: 160 bytes at boot for the NMI/IRQ/RTI
  entries, 128 bytes of bank-0 RAM re-copied at every `gsuLaunch()` call.
  Now ordinary linked code; `superfx_3d` gains 128 bytes of plain C RAM and
  loses a copy loop per job. Same frames (`diff_corpus` 84/84).

- test(luna-test): luna v1.28.1. The Super FX cache-job fixture now checks
  the job's last RAM write too: luna before 1.28.1 dropped it (a stopped
  GSU no longer clocked its RAM write buffer), a console does not; the
  tutorial's warning about it is gone.
- refactor(examples): **`sa1_starfield` runs its SA-1 code from I-RAM**,
  copied there at boot: measured on luna, ~10.7 MHz with 0.4 % of clocks
  lost to bus conflicts, against ~8.6 MHz and 20 % from ROM, the same frames
  drawn. `make clean && make SA1_CODE_IN=ROM` builds the ROM version; the
  SA-1 tutorial shows both profiles.

### Fixed
- docs: **two hardware claims corrected after arbitration.** The
  `fixMul()` NMI-callback warning no longer says the multiplier returns
  garbage during the auto-joypad read: no reference states it, and a
  main-thread probe on luna v1.30.2 reads every product right during the
  read (19 of 19); the hazard that stands is non-reentrancy. And Mode 5's
  columns: the sub screen draws the even ones, the main screen the odd ones
  — `mode5_hires`'s comment and the graphics tutorial had them inverted
  (snesdev-wiki's Backgrounds page carries the same error). The hardware
  claims rule now reads `corpus verify`'s evidence sentences, never its
  verdict.
- fix(lib): **`superfx_3d` dropped a third of its framebuffer bytes.**
  `gsuDmaFullFrame()` read OPVCT (`$213D`) once per poll iteration and never
  read STAT78, the only reset of OPVCT's read-twice flip-flop: a poll that
  ended on an odd count left the next one reading the high byte, whose bits
  1-7 are PPU2 open bus — the previous exit value, 184 — so the DMA started
  at once (snesdev-wiki; anomie, fullsnes; luna memory trace: 1 281 reads,
  then 1 read returning `$B8` at line 8). luna `--dma-trace` counted
  481 866 of 1 359 872 bytes written on visible lines, silently lost; half
  the transfers began at lines 6-12. It now reads STAT78 and OPVCT twice, starts only in a window from
  which the frame lands whole (225 - bottom to 152 + top) or waits for the
  next frame's, and writes the VRAM/DMA registers after the wait (an NMI
  in it could move VMADD). `gsuSetupHdmaBlanking()` returns only once its
  bands are on screen: HDMA starts at line 0, and the first DMA after it
  found no bottom band (3 417 more bytes lost). `superfx_3d` shows about 30
  whole frames per second instead of 53 partly lost ones; every example
  now passes luna's `unsafe_writes = 0` (`vram_dma_blank.py`).
- fix(runtime): **a Super FX cart could take a VBlank before its WRAM
  vectors existed.** crt0 enabled the NMI, then installed the `$0100-$010F`
  stubs the header's vectors point at; a VBlank in between would have
  jumped into empty RAM. The Super FX init now runs before the NMI is
  enabled.
- fix(compiler): **HiROM symbol files list RAM sections in their real bank.**
  wlalink added `.BASE $C0` to the `[ramsections]` block (a `$7E` section
  read `13e:`, bank-0 RAM `c0:`), so `symmap.py`'s far-RAM-band report saw
  none of a HiROM build's sections. wla-dx patch `8077133` (4 local patches
  now); no ROM byte changes. The far-band report also measures the free
  space below the RAM code window instead of above it.
- fix(runtime): **a Super FX job started with its IRQ on STOP unmasked no
  longer locks the CPU.** With CFGR bit 7 clear and the I flag clear (any
  game that uses a timer IRQ), the GSU's IRQ went to the user's IRQ handler,
  whose `$4211` read does not reset it, and the CPU re-entered the IRQ
  forever. crt0's WRAM IRQ entry now reads SFR bit 15 first, acknowledges the
  GSU's IRQ and counts it in the new `gsu_stop_irqs`: a game can wait for the
  end of a job on that count instead of polling (`CFGR_IRQ_MASK`,
  `CFGR_FAST_MUL` added to `superfx.h`). The GSU fixture runs a second job
  that way.

## [0.46.0] — 2026-09-27

The compiler release. Stack frames are two thirds smaller (temps whose lives
never overlap share a slot), and two emission-time checks now stop the
compiler on the bug classes that produced its silent miscompiles. A Super FX
job can run while the game keeps running. Two library fixes move sprites and
HDMA to where they belong, every public function is documented, and the test
suite runs in under four minutes.

### Added
- feat(lib): **a Super FX job can run while the game keeps running.**
  `gsuCacheLoad()` puts a GSU program of up to 512 bytes in the GSU's code
  cache, `gsuStartCached()` starts it and returns at once, `gsuBusy()` /
  `gsuWait()` follow it. From the cache the GSU does not need the ROM, so
  the CPU keeps running its game loop (`gsuLaunch()` parks it in WRAM for
  the whole job). New fixture `devtools/libtests_gsu`: seven game frames
  during a seven-frame job, no bus violation. Constraints and one open
  question on luna in the Super FX tutorial.

### Fixed
- fix(lib): **sprites drawn by the dynamic sprite engine sit on the line
  you asked for.** `oamSet()` and `oamDrawMeta()` store y − 1 (the PPU
  draws an OAM Y of N from line N+1); the dynamic engine
  (`oamDynamic*Draw`, `oamDynamicMetaDraw`) stored y itself, so the same
  y drew one line lower. Five examples move their sprites up one line:
  dynamic_sprite, dynamic_metasprite, slope_collision, mapandobjects,
  likemario.
- fix(lib): `gsuSetupHdmaBlanking()` no longer switches off every other
  HDMA channel, nor gets switched off by the next `hdmaEnable()` /
  `hdmaDisable()`: it arms its channel through the `hdma` module's record
  of `$420C` (write-only) instead of writing the register. The `superfx`
  module now depends on `hdma`.
- fix(luna-test): project tests (`make test`) run on Windows. The harness
  passed `--out /dev/null` to luna, which `luna.exe` cannot open; the
  failure was reported as "all assertions pass" next to a FAIL. It now
  uses the platform's null device and reports luna's own error.
- fix(build): a zip built from `develop` is named after the tree's
  version (`snes.h`), not after v0.17.0 (the last tag `git describe`
  reaches from develop).

### Tests and documentation
- test: `make tests` runs its luna calls in parallel (3 min 41 on 6 cores,
  byte-identical reports); corpus liveness takes a second snapshot, so an
  NMI that dies after boot no longer passes; the harness has its own unit
  tests; every compiler fixture now asserts its code (41 ported, ratchet at
  0); six examples' controls are scripted and asserted; the c_features ROM
  calls functions returning 32-bit values.
- test: luna v1.28.0 — manifests name array elements as `symbol+N`, an
  empty controller port is tested one port at a time, and the SA-1 speed of
  `sa1_starfield` is measured (~8.6 MHz; tutorial updated).
- docs: the 81 public functions no page mentioned are documented (new
  interrupts tutorial); `docs/tools/build.md` lists every Makefile knob, and
  the doc sentinel fails on one it does not name (`BPP`, read by nothing, is
  gone); `MAINTAINING.md` says what a successor needs; `compiler/ABI.md` no
  longer says 32-bit values return through the stack.

### Changed
- perf(compiler): **stack frames are two thirds smaller.** Temps whose lives
  never overlap now share a stack slot (slot colouring from liveness, qbe
  `794c6e3`). Over the examples: median frame 38 → 16 bytes, largest 518 →
  214, none past 256 any more (six functions were, in the slower
  large-frame addressing), 16 776 → 5 826 bytes in total; the deepest stack
  of the library fixture leaves 880 bytes above the C variables instead of
  572. An emission-time check stops the compiler if a temp is read from a
  slot another temp overwrote. Programs compute the same values: the ROMs
  render identically, except two whose loops now finish more work per frame
  (sprite_swarm starts one frame sooner, mode2 misses two frames fewer).
- refactor(examples): **`hdma/hdma_wave` and `hdma/hdma_wave_table` are one
  example** (decided 2026-09-05): the hand-built table animated krom-style
  at boot, pixel-identical to the old `hdma_wave_table` at both capture
  points, then A hands the ripple to the `hdma` module's `hdmaWaveH` with
  LEFT/RIGHT for the amplitude. The corpus goes from 85 to 84 examples.
- fix(compiler): four upstream cproc fixes and one QBE fix are absorbed
  without a resync: character constants with a hex or octal escape above
  0x7F (`'\xFF'`), overflow while parsing escapes, overflow in array
  growth, and QBE's exponential time in `usewidthle()`. Every ROM of the
  corpus is byte-identical; the forks' own suites pass with no new
  known-fail.
- feat(compiler): **the emitter checks the class of bug that produced four
  silent miscompiles in three months** — a 32-bit value whose high word no
  instruction wrote. Every high-word read now requires a prior write, or
  compilation stops with an internal compiler error naming the value and
  the function (`QBE_KL_CHECK_WARN=1` lists every hit instead). A copy of
  a 32-bit value now moves both words. 0 hits over the library, every
  example and the compiler fixtures; ROMs byte-identical.

## [0.45.0] — 2026-09-26

The state-of-the-project release. Eight audit agents read the SDK aspect by
aspect on 2026-09-26; this release is what their first wave fixed. The two
headline fixes are for users: **the release zip could not build a project**
(every zip since July), and **SNESMOD's stop and pause sometimes left a
note sounding** (a bug of the original driver, shared with PVSnesLib). The
Super FX gets interrupts that keep working during GSU jobs, the build
refuses the knob combinations it used to build wrong, and the docs stop
citing functions that do not exist.

### Fixed
- fix(build,ci): **the release zip builds a user project again.**
  `make/common.mk` has run `devtools/check_bank_reads.py` after every link
  since July, and `make release` did not ship it, so the zip's starter
  failed at its first `make`. The zip now carries every script `common.mk`
  runs (read from `common.mk` itself), ships the starter without build
  output, and CI extracts the zip and builds and tests a project from it
  on all four OS at every push (`make release-smoke`).
- fix(lib): **SNESMOD stop and pause no longer leave a voice sounding.** The
  driver cleared KOFF about 60 SPC cycles after setting it, under the
  S-DSP's 64-cycle poll, so a key-off was sometimes missed (8 times in 161
  on luna). One instruction moved into the gap, same size: 0 in 161.
  Music started this way also begins two DSP polls earlier.
- fix(runtime,lib): **`padIsConnected()` tells an empty port from a pad.**
  It answered 1 for an empty port; the NMI handler now reads the 17th
  serial bit of each pad port.
- fix(runtime): **Super FX: interrupts keep working during a GSU job.** The
  interrupt vectors live in WRAM, where the GSU sends them (Nintendo dev
  manual Book II §5.4.1): the NMI counts the frame and uploads OAM while
  the GSU owns the cartridge (one VBlank in three was lost before), an
  H/V-timer or GSU IRQ is acknowledged instead of running garbage from
  ROM, BRK and COP return. `gsuLaunch()` no longer touches `$4200`.
- fix(build): the build **refuses** two coprocessors at once, Super FX /
  SA-1 / DSP-1 with HiROM, SRAM with Super FX, `SRAM_SIZE` outside 1..7 and
  a non-numeric `ROM_BANKS` — each with its reason. DSP-1 + SRAM declares
  `$FFD6 = $05` (was `$03`); `ROMSIZE` is rounded up. A knob changed after
  the first build (`USE_FASTROM`, `USE_SRAM`, `ROM_BANKS`…) is no longer
  ignored; an unknown `LIB_MODULES` name is an error listing the modules;
  local headers are dependencies; the lib and the tools depend on their
  headers and included files.
- fix(build): the NMI / WRAM-port race lint runs again. It only ran when a
  `combined.asm` existed — a file the build stopped producing long ago.
- fix(tools): `smconv` refuses a file that is not an Impulse Tracker module
  (a PNG used to build a silent soundbank); two allocation bombs the fuzzer
  found (IT table counts, lodepng's pre-inflate reservation).
- fix(examples): the object engine read the map from bank $00 whatever bank
  it was in; examples' assets left bank $00 (`ASSET_SECTION`), bank $00
  minimum across the corpus 12 → 1912 bytes free.

### Added
- feat(lib): `gsuSetProgram(const void *program)` — `superfx.h` asked for it
  but only an example defined it.
- feat(build): `ROM_BANKS` and `GSU_RAM_KB` knobs; the Super FX header
  declares its Game Pak RAM (`$FFBD`, `$FFDA = $33`).
- test: luna pinned at v1.27.0: a measured stack gate on every coverage leg
  (the stack must never reach the C variables), mouse / Super Scope /
  pad 2 replayed in the coverage, `[asserts.gsu] bus_violations = 0` on the
  Super FX manifests, `padIsConnected` tested with both ports unplugged.

### Changed
- build(compiler): the cc65816 retry on a cproc segfault is retired (zero
  firings in 25 Windows builds); a crash is now reported, not absorbed.
- ci: the 50-minute fuzz session runs when `tools/` changes and weekly;
  scheduled workflows test `develop`, not the last release.
- docs: `BENCHMARK.md` re-measured — about **20 %** faster than PVSnesLib +
  816-opt on 33 functions, slower on pointer-heavy code since 4-byte
  pointers (it said 32 %). `ABI.md` documents the 32-bit return
  convention. Tutorials and tool pages no longer cite
  `colorMathSetMaskMain/Sub`, `objRegisterTypes`, `spcLoad/spcPlay`; the
  sentinel (`make lint-docs`) now fails on an SDK-shaped call no header
  declares and on a deprecated name cited as current.
- docs: `ATTRIBUTION.md` lists cmdparser (Apache-2.0, licence shipped in
  the zip), stb_image and cute_tiled.

## [0.44.0] — 2026-09-22

The audit release. Every public function of the SDK is now executed by a
test — 311 of 311, from 167 "never executed" at the start of the cycle —
and an API audit read all 36 headers against their implementations before
the v1.0 freeze. What the two found is the release: the audit's 20 verified
defects, 19 of them fixed here, and a dozen more the tests turned up —
including two silent miscompilations and an arctangent table that was a
sine. Plus a naming pass that gives one meaning to each word while the
aliases are still free, and one breaking change, `TRUE`, because a value
cannot be aliased.

### Breaking
- **`TRUE` is 1, and every predicate returns 0 or 1.** `TRUE` was `0xFF`, a
  PVSnesLib habit, and three functions returned it (`isPAL`, `isInVBlank`,
  `padIsConnected`) while every other predicate returned 1 — so
  `isPAL() == 1` was false on a PAL console and `x == TRUE` failed on the
  majority. `getRegion()` and `isPAL()` are now the same value. Code that
  compares with a literal `0xFF`, or uses `TRUE` as a mask, must change;
  `if (pred())` and `!pred()` — the documented idiom — never noticed
  either value.

### Deprecated
Thirteen functions and one macro keep working with a compile-time warning
and are removed at the next major. Renamed so that one word means one
thing:

| Deprecated | Use instead | Why |
|---|---|---|
| `scopeButtonsDown` | `scopeButtonsHeld` | "Held" meant the opposite of `padHeld` on the scope; the auto-repeat mask is now `scopeButtonsRepeat` |
| `colorMathEnable` | `colorMathSetLayers` | it REPLACES the layer set — "Enable" reads as additive, and `windowEnable` is |
| `mosaicEnable` | `mosaicSetLayers` | same |
| `sa1Init` | `sa1IsReady` | it never initialised anything; crt0 boots the SA-1 before `main()` |
| `dsp1Present` | `dsp1IsPresent` | consistency with the other chip getters (`gsuIsPresent` is new) |
| `LzssDecodeVram` | `lzssDecodeVram` | the one capitalised function of the SDK |
| `rand` / `srand` | `rngNext` / `rngSeed` | libc names for a generator that is not libc's |
| `nmiSetBank`, `irqSetBank`, `dmaCopyVramBank`, `dmaCopyCGramBank`, `hdmaSetupBank`, `OAM_SET_GFX_BANK` | `nmiSet`, `irqSet`, `dmaCopyVram`, `dmaCopyCGram`, `hdmaSetup`, `OAM_SET_GFX` | the plain forms read the bank from the pointer (chantier A6); the explicit-bank forms predate it |

`scopeButtonsHeld` is the one behaviour change: it now means "currently
down". A caller that wanted the auto-repeat mask must move to
`scopeButtonsRepeat`.

### Fixed
- fix(compiler): **on HiROM, every C pointer to a RAM variable carried a
  ROM bank.** HiROM units assemble under `.BASE $C0` and wlalink added
  that base to a RAM label's bank, so `pea.w :var` pushed `$C0` — ROM on
  HiROM. Any routine honouring the bank byte of a pointer it was handed
  read or wrote ROM instead of work RAM. LoROM was unaffected. Fixed in
  the wlalink fork; found by the first HiROM library fixture.
- fix(compiler): **the address of a local variable had an undefined
  bank.** `&local` is a far pointer, but the backend stored only its
  16-bit stack address and left the bank half holding whatever the stack
  had in that slot. Harmless for a bank-blind dereference, wrong for every
  reader that honours it — a `const T *` parameter, a library routine
  reading the bank byte. It survived because an unused stack slot reads 0
  after power-on, which is the stack's own bank.
- fix(lib): **`atan2_8()`'s lookup table was not an arctangent** — it
  tracked a sine, up to 7° off mid-octant. The axes and the diagonal,
  which every test had checked, were right. Regenerated; one mid-table
  vector found it.
- fix(lib): **`sramSave`/`sramLoad` used the LoROM address on every
  build.** HiROM battery RAM is at `$30-$3F:6000`, not `$70:0000`, so a
  HiROM save went to open bus and loaded garbage.
- fix(lib): **`snesmodFlush` crashed whenever it had something to flush**
  — it reached the SPC message pump through a `jsr` into a routine that
  ends in `plb`/`plp`/`rtl`.
- fix(lib): **five functions were handed a far pointer and dropped its
  bank** (`irqSet`, the LZSS decoder, `dmaCopyOam`, the SRAM block copies,
  `OAM_SET_GFX`) — a table outside bank $00 was read from the wrong one.
- fix(lib): **three argument bugs that symmetric test inputs were
  hiding** — `snesmodFadeVolume` read the wrong stack slot,
  `gsuSetupHdmaBlanking` had two arguments swapped, `hdmaColorGradient`
  emitted a malformed table — plus `snesmodPlayEffect` not masking its
  packed fields. Equal or zero values for distinct parameters is why they
  had survived; every new vector uses distinct ones.
- fix(lib): **`objCollidObj` returned garbage on its first call**, and the
  object workspace wrote back list links over `onscreen`. Plus a pool leak
  in `objKillAll`, unguarded null callbacks, and the documented scene-swap
  idiom leaking a stack slot per lap.
- fix(lib): **the five object routines that take a slot index now accept a
  handle.** They shifted the argument with no mask, so the natural call —
  with the handle `objNew()` returned — put the id byte into the buffer
  offset and worked on memory past the pool.
- fix(lib): **a `u8` sprite id of 256 silently overwrote sprite 0.** The
  truncation happened before the range check could refuse it. Sprite ids
  and coordinates are `u16` everywhere now (same stack slot, no ABI
  change), `fixLerp`'s `t` is a `u16` so the documented 1.0 is reachable,
  and `dsp1Multiply` is signed.
- fix(lib): nine more verified defects — a two-pass `dmaFillVRAM`,
  `nmiSet(NULL)`, `fix32Div` by zero, a `mapLoad` clamp, an
  `hdmaWaveH` clamp, an `oamMetaDrawDyn` bound, the profile module, the
  SA-1 CCNT constants.
- fix(lib,docs): two DSP-1 commands contradicted their own documentation,
  which running the real firmware settled: `Distance` reads one low on
  exact lengths ((3,4,12) gives 12), and `Range` returns the squared
  difference shifted right by 15, not the raw difference. No hardware
  reference we could find states either.

### Added
- feat(lib): **the audio and SRAM APIs report their failures.**
  `audioInit` and eleven setters return their `AUDIO_*` code instead of
  dropping it; the five SRAM copy functions return `SRAM_OK`,
  `SRAM_ERR_RANGE` or `SRAM_ERR_NO_SRAM` and a refused transfer copies
  nothing — the capacity is read from the ROM's own header.
- feat(lib): **`audioPlaySampleOn(voice, ...)`** — the caller picks the
  voice, so an envelope can be aimed before key-on and a long sound cannot
  be stolen by the eighth effect. `AUDIO_VOICE_AUTO` finally has a
  function to be passed to.
- feat(lib): **`sceneReplace()`** — the documented `scenePop(); scenePush()`
  swap cannot replace the bottom scene, so a title → game → title cycle
  leaked a slot per lap until the stack silently dropped pushes.
  `scenePush` / `scenePop` now return 1 or 0, and `objGetPointer` returns
  the slot instead of reporting failure through a global.
- feat(lib): **`const` on every read-only pointer parameter** — on this
  target that is correctness, not style: const data lives in the asset
  banks and only a const-qualified load is a far read.
- feat(docs,build): **a hardware verification protocol** — 22 ROMs, one
  check each, and `make hardware-kit` to collect them for a console
  session. Claims that no reference settles are marked as such.
- feat(luna-test): **ROM coverage is measured, not assumed** — each
  manifest's input script is replayed through `luna profile --pc-set` and
  the library fixtures are counted. 311 of 311 public functions execute;
  the ratchet fails a new one.
- feat(devtools): **four library fixtures, 282 runtime assertions** —
  the main ROM, a second for HDMA/Mode 7/SNESMOD, a firmware-gated DSP-1
  one, and a HiROM one that proved the pointer-bank defect above.

### Changed
- chore(devtools,ci): Dependabot's action bumps applied, targeting
  `develop`.
- docs: the header documentation that described designs which no longer
  exist — twenty headers and `compiler/ABI.md` — now describes the tree as
  it is. The "coordinates MUST live in an `s16` struct" warning on
  `oamSet` is gone: it described a compiler defect of early 2026, and the
  `move_sprite` manifest pins plain-`u16` motion to the pixel.

### Known
- `padIsConnected()` answers 1 for an empty port. Auto-joypad reading
  cannot distinguish an empty port from an idle pad; the difference is
  past bit 16 of a manual serial read. The fix needs a luna release that
  can model an unplugged port.
- The `superfx` module cannot be linked into a LoROM ROM: its object
  force-emits `gsuInit`, which references state defined in a SuperFX-only
  object. It is auto-added under `USE_SUPERFX=1`, where it works.

## [0.43.0] — 2026-09-17

The instrument release. The 2026-09-11 gaps review's whole prioritised
backlog ships here — every tier, 42 of its 43 items — and what matters is
not the instruments themselves but what they caught the first time they
ran: a save-erase routine that wrote a byte ramp instead of zeros, five
silent miscompilations, two heap overflows and two allocation bombs in
vendored parsers, and seven latent host bugs. Functional test coverage of
the example corpus went from 35 of 85 to 84 of 85. The one item still open
(a per-frame VBlank time budget) waits on luna folding the NMI handler's
child profile rows into their parent.

### Added
- feat(devtools,ci): **the host toolchain runs under ASan + UBSan**
  (`make test-sanitizers`, `SANITIZE=1`, CI job). Its first run found
  seven latent bugs in five programs, including a QBE use-after-free and
  a wla-65816 read before its token buffer.
- feat(devtools,ci): **the three submodules' own upstream suites run on
  the fork binaries** against known-fail ratchets
  (`make test-toolchain-suites`) — the check every PIN bump was missing.
- feat(tools,ci): **libFuzzer harnesses for every asset parser**
  (`tools/fuzz`, `make fuzz`, `make fuzz-replay`): lodepng, smconv's
  Impulse Tracker loader, cute_tiled, the Aseprite JSON parser and
  stb_image. Crashing inputs are committed and replayed on every push.
- feat(devtools,ci): **compiler host coverage** (`make coverage-host`,
  clang source-based, CI artifact). First measurement: 72.8 % of lines
  over the fork-owned files, 84.1 % over the w65816 backend.
- feat(luna-test): **an audio-output oracle** — `audio_regress.py` hashes
  300 frames of APU output for four self-playing examples, in `make tests`.
- feat(luna-test,ci): **a PAL pass** (`make test-pal`, weekly workflow):
  the corpus booted at 312 lines and 50 Hz, plus `getRegion()` / `isPAL()`
  asserts on the library fixture.
- feat(luna-test,ci): **nightly `luna bench`** over the whole corpus
  (`make luna-bench`), and `--native-res` capture for the hi-res example.
- feat(devtools): **`make test-link-modules`** links every library module
  alone and together — it found seven undeclared dependencies.
- feat(devtools): runtime assertion ROMs for **C features** (64 asserts)
  and for **collision, SRAM, the raw IRQ path, the window module and the
  region getters** (the library fixture now carries 99 vectors).
- feat(docs): **a PVSnesLib migration guide, an FAQ and a profiling
  tutorial**, and a documentation index that finally lists all 24
  tutorials, the craft guides and the tool pages — with a measured
  header-to-tutorial map naming what is still undocumented.
- feat(luna-test): **107 manifests, covering 84 of the 85 examples**
  functionally (was 35). The seven games and the input examples answer
  their pad; the rest assert what they demonstrate — VRAM and CGRAM
  destinations, S-DSP state before and after an effect, HDMA channel
  shadows, the Mode 7 matrix, OAM decoded through OBJSEL.
- feat(ci): supply-chain hygiene — every action pinned to a commit SHA,
  Dependabot, an `.editorconfig`, and a Doxygen warnings-as-errors gate
  (`make docs-strict`) after driving 56 warnings to zero.

### Fixed
- fix(lib): **`sramClear()` wrote a byte ramp instead of zeros.** The loop
  compared its index through the accumulator and never reloaded the zero,
  so byte 0 was cleared and every byte after it received its own offset.
  No example called it, so the tutorial's "delete save" path had shipped
  broken; the library fixture's save/clear/load round trip found it.
- fix(compiler): **five silent miscompilations**, found by the new
  C-feature ROM — bit-field reads returning 0, 32-bit shifts by a variable
  count shifting only the low word, signed 32-bit compares, `jnz` on a
  32-bit value, and a sign-extension clobber.
- fix(runtime,lib): vertical scroll writes `y - 1` — the PPU never outputs
  scanline 0, so the library now applies the correction for you.
- fix(compiler): four clang 18 null-plus-zero sites in cproc and QBE that
  only the sanitizer job and the upstream suites reached.
- fix(tools): **two heap-buffer-overflows in cute_tiled** (the whitespace
  scan and the error message both read past the caller's buffer, which
  the parser neither copies nor terminates) — fixed structurally by
  parsing a NUL-terminated copy.
- fix(tools): **two allocation bombs** — smconv's IT loader asked for
  3.7 GB from a sample header, and an 840-byte PNG made stb_image ask for
  2 GB from a declared IDAT length. Both bounded by what the input can
  actually supply.
- fix(tools): undefined behaviour in stb_image's PNG accumulator, and an
  unsigned alpha mask in tmx2snes.
- fix(examples): `hicolor_1792` spilled its CGRAM DMA past H-blank, which
  luna v1.23.0 made visible; the H-timer moved to a measured clean window.
- fix(ci): the Doxygen gate no longer sits in the Doxyfile, where it broke
  release builds on two platforms.

### Changed
- chore(luna-test): **luna pinned at v1.23.0** (per-frame profile rows,
  `--budget`, mid-picture CGRAM modelling, overscan).
- refactor(tools): lodepng and cmdparser live in `tools/common` instead of
  being duplicated byte for byte in two tools.
- chore(devtools): 14 compiler fixtures gained assertions; the unchecked
  ratchet went 55 to 41.
- docs(claude): the structural-defect catalogue, the roadmap and eight
  stale notes now describe the tree as it is.

### Known
- The multitap path is present but **unreachable**: nothing sets the flag
  the NMI handler tests, so pads 3, 4 and 5 are never read. See
  `KNOWN_LIMITATIONS.md`.
- `color/gradient_9bit` has no functional manifest: its effect lives
  entirely during the picture, and a manifest cannot assert a PPU register.

## [0.42.0] — 2026-09-12

The gate release: the harness captures at PPU frames, CI runs the same
`make tests` / `make lint` a contributor runs, the toolchain builds with
warnings as errors, and two new luna passes (random power-on RAM, A/B at
equal frame) start finding what zero-filled emulation could not. luna is
pinned at v1.21.0, which ships the fixes and features requested in the
2026-09-11/12 reports. A written gaps review with a prioritised backlog
drives the next releases.

### Added
- feat(luna-test): **`make tests` runs the corpus liveness pass a second
  time from pseudo-random power-on RAM** (`luna_runner.py --power-on
  random=1`, fixed seed). A ROM that reads memory it never initialised
  passes on luna's zero-fill and fails here — the class of the v0.40.0
  and v0.41.1 reset-vector fixes. First run found nine examples whose
  rendering depends on the power-on state; six are fixed below, three
  (`backgrounds/mode0`, `color/hicolor_blend`, `games/tetris`, last
  scanline only) are still under investigation.
- feat(luna-test): **`diff_corpus.py`, the Class A validation protocol** —
  `luna diff <before> <after> --frames <manifest frames> --tolerance N`
  over every example against the ROMs built before a change; MATCH with
  the boot-length offset, or DIFF with PNG pairs. `testing.md` now requires
  it before any re-baseline of a compiler or library change. First use
  validated the `-O2` toolchain rebuild: 85/85 MATCH at ±0, ROMs
  byte-identical.
- feat(luna-test): `manifests/input_two_players.toml` — the first
  two-controller functional probe (luna v1.21.0 `input2`), both `pad_keys`
  words asserted over three legs.
- test(devtools): the `a7_32bit` runtime ROM gains `r_shl8_ld` (a 16-bit
  value loaded from a table, widened to `s32`, shifted left 8);
  `test_function_ptr.c` covers const, RAM, 2D and struct function-pointer
  tables and gets a `.checks` file (`MAX_UNCHECKED` 56 → 55).
- docs(claude): **the 2026-09-11 gaps review** —
  a review of what the project and its AI agent lack on three axes
  (development information, the SNES reference corpus, tooling), 43
  backlog items in three tiers; and the list of corpus sources, index fingerprint and golden
  queries behind the hardware-claims rule.

### Changed
- chore(luna-test): **visual baselines are captured at PPU frames**
  (`--until-frame`; `manifest.toml` `default_frames = 200`, self-animating
  examples `frames = [200, 400]`) instead of instruction counts, so a
  codegen change can no longer move a capture onto another animation
  phase. One re-baseline, justified by the old instruction-keyed points
  all still matching first.
- chore(luna-test): **luna pinned at v1.21.0** — fbhash v2 (FNV-1a 64
  over the displayed RGBA, stable by construction), `--input` applied
  under `--until-frame`, `input2`, `luna profile --pc-set`, the
  `power_on`/`seed` pair in `luna test --report json`, `$43xx` readable
  under `--peek`. All 85 baselines re-keyed; 26 sprite-bearing examples
  also changed pixels because v1.18.0 drew every sprite one row too high
  (luna measured v1.20.0 against Mesen2 on the SDK's own ROMs: 100 %
  identical). One WRAM baseline (`chips/superfx_3d`) re-keyed for a
  benign boot-timing shift documented in the commit.
- ci: **the functional-tests job runs `make tests` and the lint workflow
  runs `make lint`, verbatim.** Three linters, two runtime ROM tests and
  the corpus-freshness guard enter CI for the first time; the no-op
  "functional probes" step is gone; the user-project story
  (init → build → test-update → test → FAIL path) is `make test-project`
  inside `make tests`. The cached-toolchain stamp is "now" instead of 2030
  so the freshness guard sees ROMs newer than `bin/cc65816`; the cache key
  hashes `compiler/Makefile` as its comment always claimed.
- build(compiler): **cproc-qbe and QBE build with `-O2` and warnings on;
  `-Werror` on the Linux CI legs** (`TOOLCHAIN_WERROR=1`). cproc fork
  `98ecf20` (18 patches) drops three dead fork-local symbols the flags
  exposed. `tmx2snes` loses `-Wno-implicit-function-declaration`,
  `tmx2snes` and `sa1-patch` gain `-Wextra`. ROMs byte-identical.
- build(lib): `lib/source/*.c` gets the same clang
  `-Wall -Wextra -Werror` pre-pass every example already had.
- ci: the `symmap --check-overlap` step is blocking in the build matrix
  and in `release.yml` (it used to end in `true`).
- docs: `CLAUDE.md` and `ROADMAP.md` state the post-B2 / post-#127.3
  memory model (`FAR` above $2000, C const data in the asset banks) — they
  still described the pre-#127 SUPERFREE spill. `compiler/ABI.md` is the
  arbiter for cc65816 ABI questions in the corpus (documented error on the
  upstream QBE ABI doc).

### Fixed
- fix(examples): **six audio examples cleared VRAM nowhere** (`apu_switch`,
  `echo`, `pitch_mod`, `play_noise`, `soundboard`, `speech_synth`): crt0
  enables BG1 and `consoleInit()` points its tilemap at VRAM $0400, so on
  real hardware the power-on garbage showed through the backdrop. Each now
  calls `dmaClearVRAM()` after `consoleInit()`. Found by the random
  power-on pass. Whether `consoleInit()` should clear VRAM by default is
  an open design question in the review (R10).
- fix(luna-test): user-project tests (`make test` in a scaffolded project)
  broke for one push after the frame-capture rename; restored, and the
  story now runs in `make tests` so it cannot regress unseen.
- docs(claude): two compiler-bug notes said OPEN for bugs fixed on
  2026-08-13 and in v0.21.2 (ternary address-constant bank drop, `Kl`
  shift high half); corrected, with regression coverage added instead of
  KNOWN_LIMITATIONS entries. The luna campaign note listed four luna
  issues as open that closed in v1.16.0.

## [0.41.1] — 2026-09-08

A boot-safety patch: the reset vector silences NMI and HDMA before the
memory clears, on the strength of the corpus arbitration that came back
online.

### Fixed
- fix(runtime): **NMITIMEN and HDMAEN are zeroed at the reset vector**,
  right after the forced blank and before the 8 KB bank-0 clear and the
  22 ms far-band zero-fill. They were reset only in `InitHardware`, and
  the zero-fill assumed `$4200 = 0` as a given. On real hardware, or on
  any emulator that randomises power-on state, an HDMA channel left
  enabled could write junk to the PPU or into `$2180-$2183` mid-transfer.
  Arbitrated: snesdev-wiki "Init code" — "most of the PPU registers start
  in an unknown state ... the first registers to reset should be the
  NMITIMEN and HDMAEN registers"; oldmachines — "VRAM, CGRAM, OAM and WRAM
  hold whatever the silicon happened to power up as". luna zero-fills
  everything and cannot see this class of bug.
- ci: push and pull_request runs of the same commit no longer cancel each
  other (the concurrency group includes the event name); release PRs read
  as mergeable without a manual re-run.

### Changed
- docs(runtime): the HiROM `.BASE $C0` rationale in `memmap_hirom.inc`
  cites the arbitrated mapping (fullsnes: HiROM banks 40h-7Dh with mirror
  at C0h-FFh; snesdev-wiki: the linear view of the entire ROM at $C0-$FF).

## [0.41.0] — 2026-09-07

The placement release: C const data leaves bank $00 by default, HiROM is
addressed in its full 64 KB view, and the linker fork gets its first
patch to make that correct. Plus a bench that finally measures the
const-path gains, and a CI moved to Node 24.

### Added
- feat(compiler): **C const data is placed in the memory map's asset
  banks by default** (#127.3, closes #127). QBE emits every `.rodata.N`
  as `SEMISUPERFREE BANKS ASSET_BANKS` — the directive `ASSET_SECTION`
  already used — so `static const` tables, string literals and const
  structs land in the asset banks (highest first) and bank $00 keeps the
  code. Safe because every C read of const data is a far read (#121),
  every lib call carries a far pointer (A6), and `check_bank_reads.py`
  fails the link on a bank-$01+ symbol read with bank-$00 addressing (0
  hits across the corpus). Bank $00 minimum went from 12 bytes to 71 on
  the code-heavy games, which now spill code (not data) into bank $01+
  the way `jsl` allows. Visual regression 85/85 identical.
- test(devtools): `benchrom` gains seven const-path workloads (animTick,
  animTickMeta, const pointer walks, const→RAM copy, const struct
  fields, `tab[i]`), the instrument the A9 optimiser change lacked:
  v0.39.0 → v0.40.0 measured −9 % to −54 % per call. The runner reads
  every result from one luna run instead of one per symbol.

### Fixed
- fix(build): **HiROM addressed in its full view.** Every HiROM unit now
  carries `.BASE $C0`, so a label at offset $0000 of linker bank *n* is
  addressed at `$Cn:0000` — the only mapping of that half. Until now the
  runtime's `.mul32`/`.div32` sat at `07:0000`, a WRAM mirror: any HiROM
  C program doing 32-bit arithmetic would have crashed, and the 2026-07
  attempt at #127.3 corrupted HiROM for the same reason.
- fix(compiler): **wla-dx fork, first local patch** — `.BASE` no longer
  applies to RAMSECTION labels (`$7E + $C0` was out of 24-bit range;
  `$7E + $80` under FastROM silently gave `$FE`). `symmap.py` and
  `check_bank_reads.py` fold the `$C0`/`$80` window back to the linker
  bank; the `.sym` prints one valid CPU address per line, which luna
  needs.
- fix(lib): `consoleNocashMessage` read its string through a 16-bit
  bank-$00 pointer (pre-A6); it goes through the 24-bit pointer now.
  Caught by the `debug_channel` runtime fixture the moment string
  literals moved.
- ci: the workflows' actions run on Node 24 (checkout v5, cache v5,
  upload-artifact v6, download-artifact v7, action-gh-release v3); the
  deprecation notices are gone.

### Changed
- docs(docs): `KNOWN_LIMITATIONS.md` bank-$00 ROM entry rewritten (code
  only; the one bank-blind path left is an explicit cast that drops
  `const`, guarded at link time); `.claude/rules/bank0_budget.md` records
  the shipped default and retires the "what still blocks it" section;
  `templates/assets.inc` HiROM caveat resolved; the two open hardware
  claims (HDMA mid-frame enable, INIDISP at power-on) are arbitrated
  against the SNES corpus and cited in `hdma.asm` / `crt0.asm`.

## [0.40.0] — 2026-09-07

The optimiser release: const and far accesses were pinned in QBE's
optimiser as if `volatile`; the lib alone loses 4 % of its instructions
now that only the volatile bit pins. Plus a boot fix that every emulator
with a randomised power-on state (and real hardware) could show.

### Performance
- perf(compiler): **the access flag no longer pins const/far loads in
  QBE's optimiser** (chantier A9). `load.c`, `mem.c` and `gcm.c` tested
  the whole access flag, so every const-data read, every `FAR` access and
  every load of a `const T *` / `T FAR *` pointer variable was never
  forwarded, never promoted out of its alloca, never eliminated. The
  three passes now test the volatile bit only, and cproc no longer taints
  a pointer variable's own load with its pointee's qualifiers (`lda.w p`,
  not `lda.l p`). Corpus audit: 285 const loads and 65 far accesses pinned
  by accident against 201 volatile loads. Lib −685 instructions
  (−4.25 %); estimated cycles asset −34 %, anim −17 %, panel −15 %,
  sprite −8 % — allocas holding const walkers are promoted, so a
  `*dest++ = *src++` loop loses its per-iteration round trips. Verified
  frame-identical to v0.39.0 on the whole corpus.
- feat(devtools): `CC65816_KEEP_IR=<dir>` on the `cc65816` wrapper keeps
  every translation unit's QBE IR for corpus-wide audits.

### Fixed
- fix(runtime): **force blank as the first thing after reset**. The first
  INIDISP write happened in `InitHardware`, 40.9 ms after reset once the
  bank-0 clear and the far-band zero-fill ran before it (2.5 frames,
  measured with luna). On Mesen2, which randomises the power-on state, that
  was a visible burst of garbage on first launch (not on "reload ROM"); luna
  zero-fills everything and could not show it. The reset vector now writes
  INIDISP = $8F at its 7th instruction. Reported by the maintainer on the
  v0.39.0 build.

## [0.39.0] — 2026-09-06

The far RAM release: chantier B2 lifts the 8 KB C RAM ceiling. A global
declared `FAR` lives in bank $7E (56 KB) and every access to it is
compiled bank-honouring, at the cost of the bank-0 forms or less.
breakout goes from 1436 to 6880 free bytes in bank 0, pixel-identical.

### Added
- feat(compiler): **`__far` type qualifier, `FAR` in `snes/types.h`** —
  the object is placed in `$7E:2000-$FFFF`; direct accesses take
  `lda.l/sta.l sym`, `sym[idx]` is one absolute-long-indexed instruction
  (the address add is folded away), runtime pointers go through
  `[tcc__r9]` with base+const and base+index decomposed onto `,y` and a
  per-block pointer cache. Rides on the type like `const`: static storage
  only, not `const`, dropping it into a plain pointer is a compile error,
  and `T FAR *` converts to `const T *` freely so the DMA/HDMA/asset API
  takes far buffers as they are. Initialisers work (the boot data-init
  record carries the bank) and the band is zeroed at boot (one DMA,
  22 ms). Cost (`devtools/benchrom/b2_deref`): pointer walks +3/+4 % vs
  bank 0, `arr[i]` −18 %, stores −17 % / −48 %.
- feat(devtools): `symmap.py --check-ram-budget` reports the far band
  (`OK: far RAM band $7E:2000-$FFFF: N bytes free …`) next to the bank-0
  one; runtime fixture `devtools/compiler-tests/runtime/b2_far_ram`
  (25 cells) and `cases/far_ram_forms.checks` pin every far form.
- docs(docs): **`docs/tutorials/far_ram.md`** — the two bands, the rules
  the compiler enforces, the cost table, when to use `FAR` and when not,
  the breakout migration as the worked example. `compiler/ABI.md` gains
  an address-space section (bank 0 / const ROM / far RAM).

### Changed
- feat(lib): `sramLoad` / `sramLoadOffset` and `dsp1Raster` take `FAR`
  pointers (their ASM already honoured the bank); bank-0 callers are
  unchanged. The small hot-state helpers (`rect*`, `collide*`, `anim*`,
  `audioGet*`) stay bank-0-only by design.
- feat(examples): `games/breakout`'s 4708-byte tilemap/palette/brick
  buffers and `mode7/dsp1_ground`'s double-buffered M7 tables move to
  bank $7E — 1436 → 6880 and 1744 → 3937 bytes free in the C RAM band,
  both fbhash-identical.
- feat(runtime): the data-init record is `{addr16, bank8, size16, bytes}`
  and `CopyInitData` writes through a 24-bit pointer; crt0 zero-fills
  `$7E:2000-$FFFF` before `InitHardware`.
- feat(compiler): a mutable `const T *p` global is no longer sectioned
  into ROM (cproc's `.rodata` decision consulted the pointee's qualifier);
  the narrow `mul`/`shl` paths now fire on `u8`/`u16` indices too.
- docs(docs): `KNOWN_LIMITATIONS.md`'s "all C RAM below $2000" entry goes
  🔴 → 🟡: plain objects and the link-time ratchet are unchanged, `FAR` is
  the escape, the one remaining silent path is an explicit cast.

### Fixed
- fix(lib): **HDMA enabled mid-frame ran on stale A2A/NTRL** — a channel
  enabled during active display started at the next HBlank reading a
  "table" at `$00:0000` (the `tcc__r*` scratch) and wrote that residue to
  its destination register; `hdmaSetup*` now preset A2A = A1T and
  NTRL = 1 so the real first entry loads at the next HBlank. The
  `hdma/gradient_colors` and `hdma/hdma_helpers` baselines carried the
  glitch (CGRAM entry 2 zeroed, BG1HOFS stuck at 2). The HBlank reload
  rule this relies on is to verify against the SNES corpus.

## [0.38.0] — 2026-09-05

The DSP-1 Raster release: the coprocessor now streams the per-scanline
Mode 7 matrices of the Super Mario Kart / Pilotwings ground, and a new
example drives an F-Zero split with a real camera computed on the chip.

### Added
- feat(lib): **`dsp1Raster(ab, cd, vs, count)`** — the DSP-1 Raster
  command as a lib call: streams one A/B/C/D Mode 7 matrix per raster for
  the camera set by `dsp1Parameter`, straight into two
  `HDMA_MODE_2REG_2X` payloads (M7A/M7B, M7C/M7D), and closes the stream
  the way the official manual specifies (`$8000` written in place of a D
  read). Per-word RQM handshake with 16-bit port reads: 77 scanlines per
  100 rasters. **`dsp1Target(h, v)`** — screen point → ground plane, the
  inverse of Project for picking/aiming.
- feat(examples): **`mode7/dsp1_ground`** (rung 7.4) — the Super Mario
  Kart floor: F-Zero sky/ground split, a 126-raster floor streamed by the
  DSP-1 every frame into double-buffered HDMA tables, D-pad turns the
  camera (the floor rotates in true perspective, the sky pans) and drives
  forward with `dsp1Triangle` as the movement sin/cos. Firmware-gated luna
  manifest asserts the streamed raster count.
- feat(lib): `HDMA_DEST_BGMODE` and `HDMA_DEST_TM` destination constants
  for mid-frame mode/layer switches.
- docs(docs): DSP-1 tutorial gains "The ground" (Raster pipeline, raster
  coordinate convention, the imaginary-centre pivot rule, cost) and a
  stream-resync gotcha; Mode 7 tutorial gains the DSP-1 worked pattern
  and the CPU-side write rule under the shared M7 latch.

### Changed
- docs(lib): `dsp1Parameter`'s four outputs are documented as **Vof, Vva,
  Cx, Cy** (official manual §5.4.1, verified on luna) — the previous
  "Cx, Cy, two unconfirmed words" reading was wrong. Raster numbers are
  centre-relative and down-positive; the horizon is on screen line
  `112 + Vof + Vva`, the first finite ground raster is `Vva + 2`.
- docs(tech): `dsp1_reference.md` §15 records the Raster protocol as
  measured (DSP-1B LLE, luna v1.17.0): `$0A` + Vs, sentinel only on a D
  slot (SMK's "5 setup words" are Vs + 4×`$8000`), `$1A` never returns to
  command mode and `$80` Sync cannot recover it (unconfirmed on silicon),
  `Vs = 0` duplicates the first group; Parameter sweep and Target
  semantics.
- test: WRAM oracle re-baselined for `chips/dsp1_cube` (the `.dsp1_asm`
  section grew, moving stack return addresses — visual and KAT identical)
  and captured for the new example; corpus 84 → 85 across the anchored
  docs.

## [0.37.0] — 2026-09-02

The DSP-1 v2 release: the coprocessor module gains the canonical 3D
pipeline — true hardware perspective — plus the game-logic commands, and
the `dsp1_cube` example renders with a real perspective divide computed
on the NEC µPD77C25.

### Added
- feat(lib): **DSP-1 pipeline completed** — `dsp1Project` (world → screen
  H/V + depth scale M), `dsp1Parameter` (projection-plane setup, 7 in /
  4 out), `dsp1Distance` (hardware sqrt of a 3D vector), `dsp1Range`
  (sphere test for collision/LOD), `dsp1Present` (bounded known-answer
  probe that never hangs on a missing chip), and `fixed`↔T/A bridge
  macros between the SDK's 8.8 fixed-point and the DSP-1's 1.15/angle
  formats. Projection semantics characterised empirically on luna
  (DSP-1B) and recorded: the all-zero Parameter setup is degenerate,
  `azs=$4000` makes +Y the view axis, effective focal length ≈ lfe+les.
- docs(docs): new **DSP-1 tutorial** (`docs/tutorials/dsp1.md`) — chip
  model, RQM handshake, slot types, the Attitude→Objective→Project
  pipeline, Distance/Range for game logic, firmware gotchas; DSP-1 rows
  in `API_INDEX.md`; `snes.h` opt-in list now mentions `dsp1.h` and
  `panel.h`.
- ci: the native luna **test-manifests pillar now runs in CI** (it
  previously ran only locally via `make tests`); the DSP-1 manifest
  additionally asserts the full DR/SR handshake path (`dsp1_ok = 1`),
  firmware-gated so it SKIPs cleanly on firmware-less runners.

### Changed
- feat(examples): `chips/dsp1_cube` upgraded from orthographic to
  **hardware perspective projection**; `chips/README.md` gains the 11.5
  rung and now presents the three-chip family.
- build: `USE_DSP1 := 1` auto-adds the `dsp1` module to `LIB_MODULES`
  (aligned with the SuperFX/SRAM pattern).

### Fixed
- docs(examples): the dsp1_cube README documented a `luna run --dsp1-rom`
  flag that does not exist in the pinned luna — corrected to the
  `luna state --dsp1-rom` install path; the stale Python-probes section
  of the luna-test README replaced with the manifests view; dsp1_cube
  baseline provenance repaired (visual and WRAM baselines were captured
  from different builds).

## [0.36.2] — 2026-09-02

A patch release with one linker-visible compiler fix and a full audit of
the hardware documentation against authoritative SNES references
(fullsnes, Anomie, snesdev-wiki, the official Nintendo dev manual). The
audit corrected ten documentation findings; **no library or runtime
behaviour changed** (ROMs are byte-identical — WRAM oracle 84/84).

### Fixed
- fix(compiler,devtools): **anonymous C string labels are now TU-unique.**
  Two C files each using string literals could emit the same anonymous
  label (`string.15`) and wlalink rejected the link ("Label defined more
  than once") — cproc's per-process counter restarts each translation
  unit and the w65816 backend ships the labels as plain globals. The
  cc65816 wrapper now exports a per-file stem and cproc (submodule bump)
  prefixes the labels per TU. ROM output byte-identical; new
  compiler-test case guards the prefix.
- docs(docs,runtime,tech): **hardware claims disproven by the source
  audit corrected** across `KNOWN_LIMITATIONS.md`, `docs/hardware/` and
  eight tutorials. Highlights: the SA-1 SIWP/CIWP "disputed polarity" is
  resolved (bit=1 = write-enable; the Super Famicom Dev Wiki page is
  wrong — fullsnes, the official Nintendo dev manual §4.1.25 and nocash
  agree, so crt0's `$FF` was correct all along); the OAM pair-write
  latch applies to the low table only (high-table writes are immediate);
  hiding sprites needs Y=240 *plus* the X high bit for ≥32 px sprites
  (the lib already did this); the real NTSC VBlank budget is ~50,500
  master cycles (not 35,000); a scanline is 1364 master cycles (not
  "1369 at 3.58 MHz"); the HDMA repeat-mode doctrine is rewritten (PPU
  registers latch — the mode follows the data shape, verified on luna
  with an A/B/C probe); scroll writes take effect from the next scanline
  (not "latched at the start of each frame"); `sramSave` costs 7 CPU
  cycles/byte via MVN (an 8 KB save is ~1 frame, not "~3 %").

### Added
- docs(docs): **new documented trap** — BG1 scroll and the Mode 7
  matrix registers share one write-twice latch: an HDMA/IRQ write to a
  BG1 scroll register between the two writes of an M7 register silently
  corrupts the value and the MPY result (snesdev-wiki Errata). The lib
  is unaffected (it never reads MPY); gotchas added to the mode7 and
  hdma tutorials.
- docs(rules): new auto-loaded rule `hardware_claims.md` — new hardware
  claims in the docs must be verified against the arbitrated SNES
  corpus (reference-corpus MCP) before landing; unverifiable claims are
  written as hypotheses.

### Changed
- refactor(lib): `nmiSet` is now a one-line forward to `nmiSetBank`
  (the v0.36.1 inline write dodged a QBE forwarding bug that turned out
  not to exist). Behaviour identical; WRAM oracle rebaselined for the
  jsl-instead-of-inline-stores shape.

## [0.36.1] — 2026-08-16

Two silent-failure fixes surfaced while building the `rpg` streaming overworld,
both affecting any project — not just the RPG.

### Fixed
- fix(runtime,lib): **dynamic-sprite RAM is now opt-in** — `crt0.asm` reserved
  the 768-byte dynamic-sprite VRAM upload queue (plus ~26 bytes of engine
  state) in **every** ROM, even those that never link `sprite_dynamic`. That
  ~794 bytes came straight off the 65816 stack budget (the stack grows down
  from `$1FFF` into the C-data region), so a game near the 8 KB WRAM ceiling
  could have its globals silently clobbered by a deep call chain — no error,
  just corruption. `oambuffer` had already been migrated to `sprite_dynamic.asm`
  to be opt-in; this finishes the job for the queue + state. Non-dynamic-sprite
  games reclaim ~794 bytes of WRAM (measured on the `rpg` overworld: stack
  headroom 410 → 1206 bytes). Transparent to dynamic-sprite users; validated
  pixel-identical across the corpus.
- fix(lib): **`nmiSet` installs the callback's real bank.** It hardcoded bank
  `$00`, so a VBlank callback the linker placed in bank `$01+` was installed at
  the wrong address and the NMI jumped into garbage. Post-A6 a function pointer
  is a 4-byte far pointer carrying its bank, so `nmiSet` now derives it. This
  also sidesteps a QBE miscompile that duplicated the pointer's high word when
  forwarding a 4-byte-by-value pointer parameter (`nmiSet` now writes
  `nmi_callback` inline). Any-bank VBlank callbacks work via plain `nmiSet`;
  no `nmiSetBank` or hand-rolled trampoline needed.

## [0.36.0] — 2026-08-14

A testing-infrastructure and sprite-tooling release, with one user-facing
compiler fix. The **luna-first migration completes**: every functional probe
now runs as a native `luna test` manifest — the last 19 Python probes retired,
zero left — and a stress campaign hardened luna across CPU/PPU/APU accuracy and
reliability (9 issues filed and shipped upstream, luna v1.14.0 → v1.17.0). Two
new asset tools — **palplan** and **aseprite2snes** — plus a full
Aseprite → animated-metasprite example round out the sprite pipeline.

### Added
- feat(tools): **aseprite2snes** — converts an Aseprite `--data --list-tags`
  export into OpenSNES `anim.h` `AnimClip` tables, one clip per tag, with
  per-frame durations (ms → ticks) and playback direction folded into the frame
  order. Pairs with `gfx4snes -P`: gfx4snes owns the pixels and metasprite
  table, aseprite2snes owns the timeline that indexes it. Golden-tested,
  documented (`docs/tools/aseprite2snes.md`).
- feat(examples): **aseprite_pipeline** — a sprites example whose every byte of
  animation data is machine-generated from one Aseprite project
  (`gfx4snes -P` + `aseprite2snes`), animated via `animTickMeta`/`oamDrawMeta`;
  press A to toggle the two generated clips. The living reference for the
  two-tool sprite pipeline.
- feat(tools): **palplan** — a project shared-palette planner that packs many
  `.pal` files into the SNES's 8 BG + 8 sprite CGRAM slots, merges identical
  palettes, fails loudly on over-subscription, and emits a C header of named
  offsets. Wired into the `rpg` example's sprite-palette layout.

### Fixed
- fix(compiler): a **conditional or ternary that selects a far pointer no longer
  drops the pointer's bank byte** — a silent-failure codegen bug. qbe's phi
  lowering stored only the low 16 bits of a `Kl` (4-byte far) phi result, so
  `x ? "A" : "B"` or `cond ? pa : pb` passed a corrupt pointer (wrong bank) to a
  call, return, or store. Now both halves are emitted. Guarded by a compile-time
  pin and the `a6_farptr` runtime matrix's `ph2` cell.

### Changed
- test(luna-test): **the luna-first harness migration is complete** — all 19
  remaining Python functional probes were ported to native `luna test`
  manifests (input/mouse/Super Scope, SRAM round-trip, DSP registers, DMA
  budget/safety, OAM decode, audio energy, coprocessor execution, …). The
  functional harness is now `luna test` over ~47 manifests; `probes/` retains
  only the thin orchestration helpers.
- test(luna-test): a **luna stress campaign** added accuracy and reliability
  regression probes — hardware math (`$4202`-`$4216`), open-bus/MDR, 65816
  decimal mode (BCD), PPU sprite-per-line overflow (STAT77 range/time-over),
  and a full 94-tool MCP surface sweep — each cross-checked luna == Mesen2 ==
  published reference. Nine luna issues were filed and shipped (luna v1.14.0
  → v1.17.0); the pinned binary tracks v1.17.0.
- test(compiler): the `a6_farptr` far-pointer runtime matrix is **fully green**
  (14/14) — the A6 far-deref gap closed and its stale `KNOWN_FAIL` cells were
  cleared, so every deref form is now an active regression guard.

### Documentation
- docs: the **OpenSNES showcase is the doc-site landing page**, and the craft
  and tools sections are woven into the newcomer journey.

## [0.35.0] — 2026-08-07

A documentation-and-tooling release. The developer-experience push from 0.34.0
continues: a static, build-time asset-budget report to pair with the runtime
one, a complete **Tools** documentation section so newcomers discover and learn
every asset converter from the docs, and two more game-craft guides.

### Added
- feat(devtools,build): **static VRAM/CGRAM asset-budget report** — a new
  `make asset-budget` command that weighs the converted graphics on disk (tiles
  and maps → VRAM, palettes → CGRAM) against the 64 KB / 256-colour limits, the
  build-time twin of the runtime `make budget`. It also prints a compact
  `[ASSETS]` instrument line at every example link (silent for asset-less
  builds, `SKIP_ASSET_BUDGET=1` to disable). Report-only, never a gate — an
  inventory upper bound, since streaming and palette swaps legitimately exceed
  the limits.

### Documentation
- docs(tools): a **complete Tools documentation section** (`docs/tools/`) — a
  toolbox landing page plus a presentation-and-tutorial page for each converter
  (gfx4snes, tmx2snes, img2snes, font2snes, wav2brr, smconv), wired into the
  doc site and nav. Facts verified against each tool's README and live `--help`.
- docs(craft): two **craft companions** — *camera* (deadzone, look-ahead,
  platform snapping, room-locking, all derived from one camera value) and
  *game-feel* (screen shake, hit flash via color math, hitstop, fades, palette
  cycling — the SNES-specific tricks).
- docs(craft): a **cost-by-mode table** in the planning guide — per-mode layer
  layout, bytes/tile by colour depth, and the VRAM trade for each background
  mode.
- docs(rules): the **luna-first** transitory-tooling convention (internal
  contributor rule) — everything validates through luna; internal scripts are
  transitory prototypes to be retired once luna owns the capability.

## [0.34.0] — 2026-08-04

The DSP-1 & developer-ecosystem release. OpenSNES gains first-class **DSP-1**
(NEC µPD77C25) support — the third user-programmable SNES coprocessor beside
SA-1 and Super FX — with a pseudo-3D cube example, alongside a wave of
developer-experience tooling: a project starter, a WAV→BRR sound tool, a PPU
budget report, and a hardware-grounded game-craft documentation track. The
example corpus grows 80 → 83.

### Added
- feat(lib,examples): **DSP-1 coprocessor support** (NEC µPD77C25) driven from
  C — `snes/dsp1.h` command wrappers (Multiply, Triangle sin/cos, Rotate,
  Attitude + Objective for 3D transforms, and `dsp1Init` for the `$80` resync
  handshake), the `USE_DSP1` build mode (cartridge-type `$03`), and a
  `chips/dsp1_cube` pseudo-3D example — 8 cube corners rotated in 3D by the
  DSP-1 each frame. Each command was verified on luna against known math.
  Firmware-gated tests: luna LLE-emulates the DSP-1 and needs Sony's
  (non-shippable) `dsp1b.rom`, so CI skips the firmware-dependent pillars
  cleanly while a dev with the dump gets full coverage
- feat(tools): **wav2brr** — a WAV→SNES-BRR sample converter that reuses
  smconv's own BRR encoder, plus a zero-config `.wav` → `.brr` build rule and a
  `audio/sfx_from_wav` one-shot-SFX example
- feat(build): **opensnes-starter** — a copy-out / "Use this template" project
  (a movable-sprite game with a CI workflow) that consumes the SDK via
  `OPENSNES=`, shipped in the release zip
- feat(luna-test): **`make budget`** — a per-example PPU VRAM/CGRAM/OAM
  footprint report, the runtime companion to the planning guide
- feat(examples): **backgrounds/mode2** — offset-per-tile (OPT) per-column scroll
- docs(craft): a **game-craft guide track** (`docs/craft/`) — planning your
  game, composing backgrounds, the frame budget, and from-tiles-to-levels:
  hardware-grounded *design* advice that links the universal and owns the
  SNES-specific

### Changed
- test(luna-test): luna pin **v1.9.0 → v1.13.0** — adopts the DSP-1 visibility
  work luna shipped from our request (`--dsp1-trace` / `--dsp1-trace-commands`
  and `dsp1.instructions_executed`); adds a DSP-1 coproc-liveness probe assert;
  makes `install-luna.sh` curl-first (fixes a 401 on the now-public luna repo,
  local and CI); the visual/WRAM corpus is re-baselined (benign — the ROMs are
  byte-identical, only luna's rendering/timing moved across the version bump)

## [0.33.0] — 2026-08-01

The example-curriculum release. The corpus is reorganized from the old
`graphics/{backgrounds,sprites,effects}` grouping into 17 use-case
families, grows from 74 to 80 with new showcase and capstone examples that
fill the gaps a learner would actually hit, and a latent CPU-hang in
`textPrintU16` is root-caused and fixed along the way.

### Added
- feat(examples): eight new examples across the reorganized curriculum —
  **palette_cycle** (Colour 6b) and **shadow_tint** (6c.2) complete the
  Colour family; **sprite_swarm** caps the sprites family with an honest
  OAM-throughput showcase (and the measured ~32-sprite 60 fps ceiling for
  per-sprite C motion); **panel_hud** demonstrates the 9-slice `panel`
  module in isolation; **game_skeleton** is the smallest complete
  title → play → game-over game, a fork-ready capstone; plus
  **move_sprite** (Input 4.2), **scroll_message** (Text 1.4) and **echo**
  (Audio 8.9, S-DSP reverb) from the reorg waves
- docs(examples): every family now has a README "ladder" that walks a
  learner rung by rung, and a pedagogy charter + reframed LEARNING_PATH
  present the whole corpus as a seven-stage developer's journey

### Changed
- docs(examples): the example corpus is reorganized into 17 use-case
  families (text, fundamentals, backgrounds, sprites, scrolling, mode7,
  hdma, color, windows, transitions, input, audio, maps, basics, memory,
  chips, games) — `graphics/` is dissolved entirely; a naming audit
  renames examples to consistent per-family patterns (the redundant
  `mode7_` prefix dropped, `object_size` → `sprite_sizes`, `mapscroll` →
  `map_scroll`, `slopemario` → `slope_collision`, `hires_text` →
  `mode5_hires`, `parallax_scrolling` → `parallax_scroll`)
- docs(examples): low-value duplicates discarded (`hicolor_hires`,
  `snesmod_music_hirom`); `text_test` renamed to `print_string`

### Fixed
- fix(lib): `textPrintU16` rewritten to a codegen-robust MSD-first loop.
  The old reversed-buffer/decrementing-pointer form miscompiled under
  some link layouts — the pointer underflowed the stack buffer and the
  CPU hung forever in `textPrint` — a latent hang for any game printing a
  number in a sprite-using loop. Output is byte-identical
- fix(examples): track `echo`'s `pp.brr` — the `*.brr` gitignore rule
  silently dropped it, breaking clean-checkout CI
- fix(luna-test,devtools): rename-sweep stragglers (movement-probe ROM
  path, ATTRIBUTION path, doc references)
- test(luna-test): re-key the WRAM oracle to the reorg'd example names and
  prune 44 stale pre-reorg keys — one baseline per example

## [0.32.0] — 2026-07-26

The follow-through release. The #127/#128 asset work grew its second
half, the documentation caught up with the code, and the toolchain moved
onto the upstream wla-dx v10.7 release.

### Added
- feat(build,examples): `ASSET_SECTION` picks the bank itself.
  `SEMISUPERFREE BANKS 7-1` walks from the top bank down, so declared
  payload never lands in bank $00 unless nothing else fits — no
  per-project bank choice, no silent code-bank pressure. Every link now
  reports how much declared payload ended up in bank $00 (#127)
- feat(tools): `tmx2snes -C` emits a per-cell collision grid — one byte
  per map cell from the Tiled collision layer — alongside the existing
  `-e`/`-Q` outputs, with a golden in `make test-tools` (#128)

### Changed
- build(submodule): wla-dx pin advanced to the upstream **v10.7**
  release. The SPAN regression that blocks a straight follow of `master`
  is not present in v10.7; it is root-caused, reduced to a minimal repro,
  and filed upstream as vhelin/wla-dx#729
- docs: new `map` and `panel` tutorials (both modules shipped without
  one); `game_states` reframed to lead with the `scene` stack and keep
  the manual `switch` as "under the hood"; the example index lists the
  full 74 (two complete games were invisible); stale counts and the
  Mesen2→luna narrative corrected across the guides

### Fixed
- fix(docs): every example screenshot has a unique basename. All 74
  READMEs referenced `screenshot.png`; Doxygen flattens images by
  basename, so one capture (Mario, from `mapandobjects`) served every
  page — audio pages included. Audio pages now carry no screenshot (no
  visual to show) and three effect captures were regenerated to show
  their actual effect. `IMAGE_PATH` lists each example dir and a
  doc-drift guard fails the build on a duplicate basename, a missing
  file, or a dir absent from `IMAGE_PATH`
- fix(docs): tutorial claims that no longer matched the code — the
  removed "DMA source must live in bank $00" restriction, `oamInit()`
  written without its arguments (would not compile), dead `.claude/*.md`
  links, and Mesen2 described as the accuracy reference (luna is)

## [0.31.0] — 2026-07-22

Written by building a real game. The RPG template (#7) was the forcing
function: every silent failure it hit became a fix, a guard, or a
sentence someone else will not have to rediscover at 2am. 74 examples.

### Added
- feat(examples): RPG template driven by Tiled — `res/town.tmj` carries
  terrain, per-tile collision, entity positions *and* each villager's
  line of dialogue, so adding a villager is a map edit. Two scenes (the
  town and a house interior, each with its own tileset, palette,
  collision and entities), a HUD with hearts and a purse, tile-exact
  collision and a 9-slice dialog box (#7)
- feat(lib): opt-in `panel` module — 9-slice boxes on a BG layer.
  Several panels share one tilemap and one upload, the caller owns the
  buffer (2 KB is a quarter of a game's RAM band — the cost stays
  visible), and `panelFlush()` does its DMA under forced blank so the
  #130 trap cannot be reached through it (#123)
- feat(tools): `tmx2snes -e` emits the Entities layer as C defines
  (struct shape + rows, custom properties included) and `-Q` emits a
  quadrant-ordered 64x64 tilemap for the `background` module. The `-Q`
  golden is byte-identical to the RPG's hand-written Python converter.
  New golden suite in `make test-tools` (#128)
- feat(tools): `gfx4snes -c FILE` imposes a palette and fails, naming
  the colour and the pixel, when the image uses one that is not in it.
  Adaptive quantisation is a function of the whole image, so adding a
  tile re-derives all 16 slots and shifts every existing tile's hue —
  which is how the RPG's roads turned pink (#131)
- feat(build): `ASSET_SECTION` (templates/assets.inc, included in every
  assembled file) plus a post-link report of how much asset payload sits
  in bank $00. Assets travel as far pointers or const far reads, so they
  never needed the code bank; the RPG went from 12 to 9902 free bytes
  there (#127)
- docs: `docs/API_INDEX.md` — the SDK indexed by what you are trying to
  do, with the example that does it. Its example paths are checked by
  the doc-drift sentinel (#126)

### Fixed
- fix(compiler): a `const` array of structs indexed at runtime kept its
  bank byte. Three defects in a chain, the first two masking each other:
  `convert()` used QBE's native class model (`l` is 8 bytes) on a target
  where `l` is 4; the pointer-arithmetic widening keyed on the C type
  kind, which repaired that by accident while truncating already-wide
  member addresses; and QBE's load forwarding, reachable only once the
  first two were fixed, served byte loads out of a word load by shifting
  16 and 24 bits from a load that fetched 2. Closes #132 and takes the
  A6 far-pointer matrix from 7/8 with 4 XPASS to **8/8 with 5 XPASS**
- fix(lib): `collideTile`/`collideTileEx`/`collideRectTile` take a
  `const` tilemap, so a collision map may live in any bank. It compiled
  to `lda.l $0000,x` before — bank $00, silently, whatever the map's
  real bank. `collision_demo` had paid 224 bytes of WRAM to work around
  it
- fix(lib): pointers to caller-owned read-only data are `const`
  throughout `dma`, `background`, `sprite`, `map`, `lzss`, `object` and
  `sram`. The SDK was forcing `const` *off* users' own assets, which
  then made every C index of them a bank-$00 read (#122)
- fix(lib): `oamInit`'s second parameter is named `name_base` and
  documented as a page number 0-7, with `OBJ_NAME_BASE(addr)` to convert
  from a VRAM address. Passing an address — the natural mistake — masks
  to 3 bits and renders sprites as background garbage (#122)
- fix(tools): `tmx2snes` minifies the JSON before parsing, so a
  pretty-printed `.tmj` works; a real parse failure now reports
  cute_tiled's reason and line instead of a bare "Cannot load map"
  (#125)
- fix(tools): `gfx4snes` warns when an image is not an exact multiple of
  the block size — the last row is built from pixels that are not there
  (#122)

### Documentation
- docs(lib): the VRAM write window on `setBrightness` and `dmaCopyVram`.
  `setBrightness(0)` blacks the screen but leaves the PPU fetching, so
  writes are still dropped; only `setScreenOff()` opens the window. The
  failure survives testing — a small transfer lands in VBlank and is
  correct every time (#130)
- docs(lib): `dma.h` claimed source data must live in bank $00. That has
  been false since chantier A6; the stale note is where a wrong bank-$00
  claim about `dmaCopyCGram` in #122 came from
- docs(lib): `oamHide()` carries the reason to call it — OAM coordinates
  wrap, so an off-camera entity reappears somewhere plausible rather
  than vanishing (#129)
- docs: the top-down straddle convention in the collision tutorial, and
  the `-s` rule in the sprite tutorial (`-s` is the SPRITE's size, not
  the tile size) (#124, #122)

### Testing
- test: `make tests` now runs the per-frame WRAM oracle, which only CI
  ran. The gate contributors are told to run must be the gate CI runs

## [0.30.0] — 2026-07-15

The PeterLemon port series: six krom demos reproduced in C with measured
parity (pixel-exact / IoU 1.0 / cycle-exact cadence), each landing the
SDK surface it exposed as missing. 63 examples.

### Added
- feat(lib): H/V-timer IRQ surface — `irqSet`/`irqSetBank`/`irqClear`,
  `irqSetHTimer`/`irqSetVTimer`, `irqEnable`/`irqDisable`; raw crt0
  dispatcher (`jml [irq_callback]`, zero imposed overhead) with the
  ASM-only handler contract documented in `interrupt.h`
- feat(lib): SETINI video surface — `videoSetInterlace`,
  `videoSetObjInterlace`, `videoSetOverscan`, `videoSetPseudoHires`,
  composing through a write-only-register shadow
- feat(lib): `hdmaSetupIndirect` (the indirect HDMA the header promised)
  + `HDMA_DEST_M7B/C/D` defines
- feat(examples): six krom (Peter Lemon) ports, each with a
  register-fidelity table and measured parity in its README —
  `hdma_wave_table` (repoint animation, residual-0 displacement field),
  `hdma_indirect_gradient` (pixel-exact), `hicolor_1792` (1792 colors
  via H-IRQ CGRAM streaming, cadence cycle-exact in luna AND Mesen2),
  `mode7_perspective_rotate` (full matrix per scanline, IoU 1.0000 at
  90°), `hires_text` (512×448, Mode 5 + interlace), `window_multi_hdma`
  (both windows per scanline), `gradient_9bit` (0 differing pixels)
- feat(devtools): `check_bank_reads.py` (bank-blind C read post-link
  guard, #104), `check_corpus_fresh.py` (stale-corpus gate, #105),
  `m7ptables.py` (Mode 7 table extraction + 32256/32256 math
  verification), `hicolor64.py` (per-tile-row palette converter)
- test(luna-test): blank-baseline guard — a broken ROM can no longer
  self-certify a black frame (#115); NMI-context math + #114 + #99
  regression pins in the libtest ROM (24 vectors)

### Fixed
- fix(runtime): NMI-safe mul/div — C's `*`/`/`/`%` inside nmiSet
  callbacks silently returned auto-joypad garbage (hardware mul/div
  unit conflict); the runtime now takes software paths in NMI context
  (#113). `fixMul`/`fixLerp` stay hardware and carry loud warnings.
- fix(compiler): signed division through explicit casts — cproc's
  stale pre-16-bit-int signedness heuristic forced `(s16)` casts of
  unsigned-derived operands back to unsigned div/mod/shr/compares
  (#114); signedness now follows the operand type per the C standard
- fix(lib): `consoleInit` left the OPHCT/OPVCT latch read pointers
  mid-sequence (single-read rand seeding) — every later latched
  H/V-counter read was hi/lo-swapped garbage
- fix(lib): `nmiSetBank` restored NMITIMEN from a literal, clobbering
  timer-IRQ enable bits — all $4200 writes now compose through a shadow
- fix(lib): map getters read their $7E tables with long addressing —
  usable from C (#103)
- fix(examples): `fix32_orbit` renders its orbiting dot for the first
  time — mis-interleaved 4bpp tile data + wrong OBSEL base, masked for
  weeks by a black baseline (#115); `oamInit` tile_base doc corrected
  ($2000-word steps, not $1000)

### Changed
- docs: effects-arc techniques integrated into the hdma/window/mode7/
  graphics tutorials; hi-res physics explainer; KNOWN_LIMITATIONS entry
  for fixMul-in-NMI
- build: targeted gitignore artifact names replace the *.asm/*.bin/*.h
  catch-alls (fresh-checkout builds were losing committed assets)
- chore(luna-test): pinned luna bumped to v1.9.0 (`--force-mapper` on
  run, typed `dma.channels[]` state, `luna frames`)

OpenSNES is forked from [PVSnesLib](https://github.com/alekmaul/pvsneslib). This changelog
covers changes made since the fork.

## [0.29.1] — 2026-07-09

Two compiler/tool correctness fixes surfaced while wiring the anim module
(#97) — both matter for editor-generated content (Cooper).

### Fixed
- fix(compiler): u8 read-modify-write through a pointer now re-reads the
  correct page (#99). qbe w65816 ran the 16-bit pointer-address reload in a
  byte load's indirect path while still in 8-bit mode (a preceding byte
  store left A 8-bit and byte ops skip the entry `rep #$20`), so it loaded
  only the pointer's low byte and dereferenced the wrong page — for structs
  outside page zero. Reached `consoleInit`'s PPU-register read; the fix adds
  the `rep #$20` the store-indirect path already used. Pinned by
  `test_rmw_ptr_reread` (codegen) and the libtest `r_rmw_u8` runtime vector.
- fix(tools): gfx4snes `-T` emits 8x8 OAM character names, not block indices
  (#100). `metasprite_save` emitted the map's block index while the saved
  `.pic` is a fixed 128px-wide raster, so the tables rendered wrong for
  16/32px blocks. Now emits positional names (`(p/bpr)*(sub*16)+(p%bpr)*sub`);
  the `-F` path stores the canonical block's reading-order position so
  flip+canonical stays correct for multi-mirror sheets. Two golden fixtures
  added.

### Changed
- chore(luna-test): rebaselined 2 visual + 49 WRAM streams. The #99 fix adds
  4 instructions to `consoleInit` (called by every example); captures keyed
  on instruction-step count shift by that offset — same behaviour, offset
  state (verified: 54/56 render identically, the 2 timing-sensitive displays
  render valid frames, `is_pal_system` unchanged).

## [0.29.0] — 2026-07-07

Cooper's two asks land: a **declarative animation player** (the anim module,
with a public layout contract editors can emit) and **`make test` for user
game projects** (the SDK's luna harness, packaged and project-rooted).
Dogfooding the new module surfaced two compiler bugs and a hole in the
bank $00 ratchet — all fixed at the root layer, and the whole class of
platform-dependent lib const spills is now structurally impossible.

### Added
- feat(lib): `anim` — opt-in declarative animation module (#97). AnimClip
  (ROM, 12 bytes) + AnimPlayer (RAM, 8 bytes) are a public tooling contract;
  `animPlay` (continue-if-same) / `animTick` / `animTickOam` /
  `animTickMeta` / `DECLARE_ANIM_CLIP`; frame values are opaque u16
- feat(tools,build): project test harness — `make test` / `make test-update`
  in any user project, opt-in by the presence of `test/manifest.toml` (#98).
  Three oracles: WRAM asserts by symbol name, fbhash visual baselines
  (multi-point), and the in-ROM SNES_ASSERT/WDM channel. `opensnes test`
  CLI command; the game template scaffolds a verified manifest
- feat(tools): gfx4snes `-T` emits OBJ_FLIPX/OBJ_FLIPY attributes when tile
  dedup kept a flipped variant (golden-tested; closes the metasprites.c TODO)
- ci: end-to-end user-story step (init → build → test-update → test,
  including the failure half)
- docs: animation tutorial leads with the anim module; GETTING_STARTED gains
  "Test your game"; MetaspriteItem tile units documented as a contract
  (gfx4snes -T block-unit mismatch tracked as #100)

### Changed
- refactor(examples): animated_sprite, metasprite and likemario animate via
  the anim module (metasprite is now self-animating with two-point capture;
  likemario's mario_animate() is a 6-line state→clip mapping)

### Fixed
- fix(compiler): ROM-const numeric DW/DL fields emit the full 4-byte slot —
  WLA's `.dl` truncates numbers to 24 bits (found by dogfooding; the u8 RMW
  pointer bug also found is tracked as #99 with an XFAIL vector)
- fix(devtools): symmap hard-fails ANY C const section spilled past bank $00
  by parsing the linker's `.rodata.N` sections — named top-level statics
  were invisible to the old string.N heuristics (likemario's clips shipped
  a silently dead animation right through the ratchet)
- fix(lib,devtools): lib C modules carry no ROM const data (hdma sine +
  channel masks, text hex digits, math atan LUT) — WLA-DX section placement
  varies by platform, so a tight example could spill a lib LUT to bank $01+
  on one OS only (caught live on the macOS CI leg). Enforced by a new
  `make lint` check (`devtools/check_lib_rodata.py`)
- build(release): the SDK zip now ships the project test harness AND the
  post-link checks (`symmap.py`, `check_nmi_wram_race.py`) that
  make/common.mk runs — release users were silently skipping both
- fix(tools): `opensnes init <absolute/path>` no longer breaks the generated
  Makefile (leaf name used for TARGET/ROM_NAME)

## [0.28.0] — 2026-07-06

luna becomes OpenSNES's **sole emulator** — automated pillars *and* a
feature-complete interactive debugger. A same-week collaboration with the
luna project (epic luna#63) shipped first-class breakpoints, native WLA-DX
symbol resolution and a 39-tool MCP surface; OpenSNES consumed each release
the day it landed. Mesen2 is now an optional third-party alternative, the
Lua debugging layer is gone entirely, and the test harness asserts by
variable name.

### Added
- docs(tutorials): `debugging.md` — the six standard interactive-debugging
  workflows on luna's CLI + MCP surface (state inspection,
  who-writes-this-variable via breakpoints, break-at-function, OAM
  shadow-vs-hardware, poke-and-observe, temporal-artefact capture)
- feat(tools): `opensnes doctor` detects the luna CLI (pinned binary,
  `$LUNA_BIN`, or PATH) and reports its version; `luna-gui` joins the
  GUI-emulator detection for `opensnes run`

### Changed
- chore(luna-test): pinned luna bumped v1.1.0 → v1.7.0 (v1.6.0
  interactive-debugger parity + v1.7.0 GUI step/breakpoints and CLI symbol
  resolution). One legitimate visual/WRAM rebaseline pair at v1.6.0
  (HDMA-faithful gradient, timing-phase cube rotation), zero drift at v1.7.0
- refactor(luna-test,test): the probes and runtime-assertion ROMs assert and
  peek **by symbol name** — luna resolves the auto-detected `<rom>.sym`
  natively, and the harness's duplicated wlalink parser is deleted
- docs(rules): luna-first debugging everywhere — the workflow rules that
  still made a manual Mesen2 pass mandatory (in contradiction with
  testing.md since the luna migration) are re-pointed; Mesen2 remains cited
  only as an optional alternative and as the historical accuracy reference

### Removed
- refactor(devtools): `devtools/snesdbg/` — the Mesen2-bound Lua debugging
  library (~2,360 LOC, zero automated usage). Its four workflows live on in
  `docs/tutorials/debugging.md` over luna MCP; no Lua remains in the
  repository

### Fixed
- fix(luna-test): the aim_target WRAM baseline had been captured from a
  stale local ROM — caught by the WRAM CI gate disagreeing on both arches,
  restored from a clean build (the example had in fact never drifted)

## [0.27.1] — 2026-07-05

Documentation-site branding and repository housekeeping.

### Added
- feat(docs): OpenSNES brand theme for the documentation site — palette
  extracted from the logo (SNES-violet primary in light mode; logo-navy page
  with terminal-green links in dark mode), the logo's tri-color accent bar as
  a page-top signature, and the logo + wordmark now present on every page.
  Every text/background pair verified WCAG AA

### Fixed
- fix(docs): the docs site rendered a raw "Toggle main menu visibility"
  checkbox on every page and showed no project name or logo anywhere — the
  custom Doxygen header had dropped the standard title area and the
  `tabs.css` link; both restored

### Changed
- docs: stale migration-era claims retired (luna-test "Phase 1 prototype"
  framing, dead `/tmp` report links, BENCHMARK.md "currently DISABLED" while
  the re-homed suite gates CI, contradictory fbhash/SHA-256 phrasing)
- build: `git status` no longer stays noisy from the pinned wla-dx
  submodule's in-tree build artifacts (`ignore = dirty`; SHA drift remains
  guarded by `make verify-toolchain`)

## [0.27.0] — 2026-07-04

Hardening release, driven by a full project review: silent-failure fixes in
the library, a broad test-coverage wave (WRAM CI gate, linux/arm64 functional
leg, asset-tool golden tests, lib assertion ROM, compiler-fixture ratchet,
multi-point visual regression), a root-cause verdict on the historical MSYS2
cproc segfaults, and a first API pruning.

### Added
- test(lib): `libtest` assertion ROM — executes lib functions with known
  vectors (div16/mod16/mul16/sqrt16, text cursor-wrap sentinel) and asserts
  the WRAM results via luna; wired into `make tests` and CI
- test(tools): golden-output tests for gfx4snes and smconv (`make test-tools`
  + a lint-workflow job) — the asset converters previously had zero tests
- test(luna-test): the WRAM-state regression now gates CI on both arches
  (54/56 examples; the two cross-arch-fragile ones are excluded by default,
  `--all` includes them against a same-arch baseline)
- test(luna-test): multi-point visual regression, opt-in per example via
  `manifest.toml` `steps = [a, b]` — a timing shift breaks some-but-not-all
  points (reported as "timing drift?") while a real regression breaks all;
  enabled for the two self-animating examples
- ci: the functional-tests job runs on linux/arm64 too (a shipped release
  artifact never executed a ROM in CI before), and release builds get a full
  luna corpus-liveness smoke pass on both Linux arches before upload
- ci(compiler): cproc segfault-retry telemetry — every Windows build reports
  its retry count in the job summary; the MSYS2 diagnostic workflow is
  repaired (it referenced a dead test tree) and now a monthly gating monitor
- feat(devtools): doc-drift sentinel extensions — soft-wrapped (multi-line)
  count claims, `Examples (N)` / `(N / N)` forms, example-path existence,
  per-category sums in `examples/README.md`, ROADMAP footer date, and a
  stale-ASM-bank-comment anchor
- build(tools): `make clean-examples` (keep the toolchain, clean the ROMs);
  `opensnes doctor` checks the host `cc`; `make verify-toolchain` prints the
  (unpinned) host preprocessor identity
- build: `USE_SUPERFX := 1` auto-adds the `superfx` lib module, like
  sram/snesmod

### Changed
- refactor(lib): **`oamSetVisible` and `OBJ_SHOW`/`OBJ_HIDE` removed** — the
  show direction was structurally a silent no-op (SNES visibility is
  Y-position-based, there is nothing to restore); use `oamHide()` to hide and
  `oamSetY()`/`oamSet()` with a valid Y to show
- test(compiler): all 66 fixtures compile on every run (56 were previously
  never exercised) with a ratchet on unchecked cases; `test_metasprite`
  compiled for the first time (missing SDK include path, caught immediately)
- test(compiler): the `a6_farptr` far-deref runtime gate is wired into
  `make tests` and CI (xfail-tolerant; runtime fixture ROMs now rebuild from
  clean so a stale artifact can't produce a misleading verdict)
- ci: the Windows make-level retry loop is dismantled — a broken build fails
  honestly; the narrow cc65816-level retry (exit-139-only) stays, counted
- ci: pinned Doxygen is fetched from the official GitHub release with SHA-256
  verification (doxygen.nl started returning 403 to CI runners; the download
  was also the last unverified binary fetch)
- docs: ROADMAP, `examples/README.md` and `GETTING_STARTED.md` resynced with
  the real tree (56 examples, regenerated inventory, shipped CLI status,
  dead `superfx_3d` path fixed)

### Fixed
- fix(lib): **text cursor overflow** — `cursor_y` was never bounded, so
  printing past row 31 wrote beyond `tilemapBuffer` into adjacent bank-`$00`
  WRAM (silent corruption); `textPutChar` wraps, `textFillRect`/`textSetPos`
  clamp
- fix(lib): `RGB()` masks each component to 5 bits so an out-of-range value
  can't bleed into the neighbouring channel (compile-time-folded at every
  existing call site — ROMs verified bit-identical)
- fix(luna-test): the WRAM runner could hash a stale trace file when
  `wram-trace` failed silently, poisoning the baseline (caught live); it now
  unlinks the output first and checks the exit code
- fix(build): the cc65816 wrapper's cproc stderr capture moves from a
  hardcoded `/tmp` path to `mktemp` under the cleanup trap
- docs: stale pre-A6 "BANK LIMITATION" claims in `dma.asm`, a contradictory
  bank-`$00` threshold comment in `common.mk`, the phantom `sed` stage in the
  pipeline docs, and pre-luna-migration claims in the test docs reconciled

### Performance
- perf(lib): `div16`/`mod16` rewritten as bounded binary long division —
  the previous repeated-subtraction loop was O(quotient)
  (`div16(65535, 1)` took 65535 iterations)

## [0.26.0] — 2026-07-02

Source-level C debugging for the Cooper VS Code extension, plus the animated
example gallery and a docs-integrity pass.

### Added
- feat(compiler): source-level debug info, opt-in via `CC65816_G` — `; @cline`
  PC↔C-line markers, typed `; @dbglocal` locals, and a `.dbg` aggregate-layout
  sidecar, consumed by Cooper. A normal build stays byte-identical (verified in
  CI); debug metadata is emitted only under `-g` (#92)
- feat(examples): animated `demo.gif` for 7 dynamic examples (mode7,
  parallax_scrolling, transparency, hdma_wave, hdma_helpers, mosaic, fading) (#90)
- ci(compiler): CI coverage for the `-g` debug path (`check_debug_info.sh`) (#92)

### Fixed
- fix(compiler): debug metadata no longer perturbs release codegen — gate the
  emission behind `CC65816_G` (cproc) and exclude `dbgloc` from inline
  eligibility (qbe), so inline helpers like `colorMathEnable` don't spill a
  duplicate symbol (#92)
- docs: repoint the dangling references to the removed `hdma_gradient` example (#91)

## [0.25.0] — 2026-06-29

Onboarding & developer-experience release. The first impression now matches the
project's goal of being approachable at any level, and the `opensnes` project CLI
— previously uninstalled and undocumented — is shipped as the headline "start
your own game" path.

### Added
- feat(build,tools): ship the `opensnes` project CLI (`init` / `build` / `run` /
  `doctor`) — installed into `bin/` and the release zip; scaffolds a working
  project from `blank` or `game` templates (#88)
- docs: `SECURITY.md` — private vulnerability disclosure policy and supported
  versions (#87)
- docs: `examples/basics/fix32_orbit` gains a README + screenshot, completing the
  "every example has a README and screenshot" guarantee (#87)

### Changed
- docs: README "Who is OpenSNES for?" reframed from a gatekeeping list into
  on-ramps by level (new-to-SNES / comfortable / porting+perf) (#87)
- docs: `GETTING_STARTED.md` "Create Your Own Project" is now CLI-first, with the
  hand-written Makefile + `main.c` kept as a manual alternative (#88)

### Fixed
- fix(tools): the CLI `blank`/`game` templates now compile against the current
  API (`textModeInit()`); the `game` template renders a visible, D-pad-movable
  sprite (#88)
- fix(build): `.vscode/tasks.json` test tasks pointed at `tests/*.sh` removed in
  the luna migration — now `make tests` / `make test-compiler` (#87)
- docs: link `luna` mentions in the README to the luna project

## [0.24.0] — 2026-06-28

First release with a native Linux **aarch64 (arm64)** SDK package. The
release pipeline now builds on a GitHub-hosted `ubuntu-24.04-arm` runner
alongside the existing x86_64 Linux, macOS, and Windows targets.

### Added
- ci(release): add Linux arm64 (aarch64) build target — each tagged
  release now ships `opensnes_<tag>_linux_arm64.zip` (#85)

## [0.23.0] — 2026-06-23

API-consistency & documentation-quality release, from a 3-agent audit (API
currency, magic numbers, developer experience). One breaking API fix, two new
constant sets, and a deep doc-rendering fix.

### Changed
- **BREAKING — `textInit()` takes a VRAM word address** (was a byte address). It
  was the SDK's lone unit inconsistency: every other call (`dmaCopyVram`,
  `bgSetGfxPtr`/`bgSetMapPtr`, `oam*`, `textLoadFont`) already uses word
  addresses. Migration: pass `W` where you used to pass `W * 2`;
  `TEXT_DEFAULT_TILEMAP_ADDR` is now `0x3800`. All in-repo call sites updated;
  runtime result unchanged (visual regression 56/56).

### Added
- `VMAIN_INC1` / `VMAIN_INC32` (registers.h) — named VRAM-increment modes,
  replacing raw `REG_VMAIN = 0x80/0x81`.
- `SCREEN_WIDTH` (256) / `SCREEN_HEIGHT` (224) (video.h).

### Fixed
- **Docs rendering**: inline `code` spans inside `"..."` quotes were mangled by
  Doxygen (literal `<tt>`/`<em>` tags / raw backticks leaking into the published
  pages). Fixed the affected tutorial + header spans, and **pinned Doxygen to
  1.16.1** for the docs build (ubuntu's 1.9.8 has a severe form of the bug that
  was breaking the live GitHub Pages site).
- **Onboarding doc drift**: phantom `consoleDrawText()` in GETTING_STARTED (won't
  link) → `textModeInit`/`textPrintAt`; stale `oamSet` framesize warning removed;
  `oamSet` signature corrected in TROUBLESHOOTING + tutorials (was the old
  PVSnesLib arg order); `types.h`/`CLAUDE.md` int/long sizes corrected to the
  post-A1 truth (int=2, long=4); example counts → 56; `sa1_hello` comment
  0xA1→0xA5; `video.h` stale `@todo` removed.
- `simple_sprite` init order (`setMode` moved before VRAM/OAM setup); raw `0x40`
  H-flip → `OBJ_FLIPX` across likemario/koopatroopa/slopemario.

### Tooling
- New doc sentinels: phantom-API detector (GETTING_STARTED/TROUBLESHOOTING) and
  `check_doc_render.py` (scans the generated HTML for un-rendered Markdown);
  example-count drift check extended to onboarding docs. All wired into CI.

## [0.22.0] — 2026-06-23

Developer-experience & test-infrastructure release. **No lib / compiler / runtime
API changes** — those shipped binaries are unchanged from v0.21.3; the gains are
new devtools, a major test-harness expansion, and two examples migrated to a
generated VRAM layout (which render pixel-identically).

### Added
- **VRAM layout tooling** (`devtools/vram_layout/`): a declarative per-example
  `vram.spec` → an OR-Tools CP-SAT solver generates a committed `vram_map.h` of
  base addresses (aligned, non-overlapping, fit, min high-water). ortools is
  generation-only (pinned seed → reproducible); the build consumes the committed
  header and never needs it.
- **VRAM linter** (`make lint-vram`, CI): pure-stdlib gate that flags a misaligned
  BG/sprite base (silently masked by the hardware → wrong tiles) and validates each
  committed `vram_map.h` against its `vram.spec`. Catches the silent-failure class
  statically; never false-fails.
- **Test-harness expansion** (luna): coprocessor-execution proof (Super FX / SA-1
  instruction traces) with SA-1 chip→I-RAM handshake assertion; SRAM battery
  power-cycle round-trip; debug-channel runtime harness (`SNES_NOCASH` / `SNES_ASSERT`
  → `--nocash-out` / `--wdm-out`); SNES Mouse and Super Scope input probes; and a
  VRAM-DMA **timing-safety** check (`force_blank`) that asserts zero VRAM writes
  during active display — the #1 silent failure, testable for the first time.
  Functional probes 10 → 14.

### Changed
- **Test backend**: pinned luna `v1.0.0` → `v1.1.0` (peripheral input + `force_blank`
  trace column, both from our RFE). No rendering drift (visual regression 56/56).
- **Examples**: `collision_demo` and `metasprite` migrated to the generated
  `vram_map.h` (single source of truth, no magic numbers); identical rendering,
  ~24 KB / ~16 KB of VRAM high-water reclaimed respectively.

### Docs
- `gh` auth-via-`.env` convention note.

## [0.21.3] — 2026-06-22

Maintenance release — test-backend pin bump only. **No API / library / runtime /
compiler changes**: the shipped compiler, library and example ROMs are unchanged
from v0.21.2. This release captures the luna v1.0.0 migration on `main`.

### Changed
- **Test backend**: pinned luna bumped `v0.3.2` → `v1.0.0`
  (`testing/luna.version`). The v0.3.x releases were removed upstream,
  which broke CI; v1.0.0 is CLI-compatible and produces no rendering drift
  (visual regression 56/56). Affects the dev/CI test harness only.

### Internal
- A6 (24-bit far-pointer deref) chantier investigation recorded across attempts
  #1–#3: a real latent `Ocopy` high-half bug was fixed, but the deref-far
  approach needs bank-byte preservation across *every* `Kl` move site; two
  strategic options documented for a future attempt. Not shipped (develop clean,
  WIP preserved on `wip/a6-deref-attempt3`).

## [0.21.2] — 2026-06-22

Patch release — one compiler correctness fix (32-bit arithmetic) plus the
test-infrastructure that found it. No API / library / runtime changes.

### Fixed
- **Compiler (32-bit `Kl`)**: arithmetic shift-right of a *negative* 32-bit
  constant was constant-folded with the sign dropped — `(s32)-256 >> 4` gave
  `0x0FFFFFF0` instead of `0xFFFFFFF0`. QBE's fold pass evaluated the `Kl` shift
  as 64-bit on a zero-extended constant; on w65816 `Kl` is 32-bit, so `Osar` now
  folds with 32-bit signed semantics (`compiler/qbe/fold.c`). (chantier A7)

### Added
- 32-bit (`s32`/`u32`) **runtime-correctness fixture**
  (`devtools/compiler-tests/runtime/a7_32bit/`, 18 cases checked via
  `luna state --assert`), wired into `make tests` and CI — a permanent codegen
  gate the static C→ASM checks can't provide (they pass even on broken 32-bit
  arithmetic).

## [0.21.1] — 2026-06-22

Test-infrastructure hardening + cleanup release. No SDK API, library, compiler,
or runtime changes — existing ROMs build byte-for-byte the same.

### Added
- luna test-harness probes for coverage axes the old harness never had:
  **audio** (SNESMOD SPC voices + PCM RMS), **VRAM/ARAM content**
  (`--dump-vram`/`--dump-aram` upload verification), **decoded sprite structure**
  (`assets-dump` `oam.json`), and a **VBlank DMA-budget** estimate (`--dma-trace`).
  `probes/run_all.py` now runs 10 probes.
- `devtools/symmap/test_symmap.py` — regression test pinning `symmap.py
  --check-overlap` against committed `.sym` fixtures (broken map must fail, clean
  must pass); wired into the Lint workflow. Re-homes the orphaned
  `tools/debug-fixtures/`.
- `make test-wram` — local WRAM-state regression tool (`wram-trace` per-frame hash
  stream); not a CI gate (WRAM content, unlike the framebuffer, is not a luna
  cross-arch guarantee).

### Changed
- Bump the pinned luna binary **v0.3.0 → v0.3.2** (no rendering drift; visual
  baselines byte-identical). `LUNA_VERSION` now reads `testing/luna.version`
  (single source of truth with `install-luna.sh`).
- Commit-scope lint accepts comma-separated scopes (`feat(compiler,lib): …`).

### Removed
- `.github/workflows/benchmark.yml` (disabled, contained dead `node
  opensnes-emu/...run-benchmark.mjs` steps; the cycle benchmark is re-homed to
  `devtools/cyclecount/bench.py` and runs in CI).

### Fixed
- Retire all dead references to the removed snes9x/Node test backend from active
  files: the Claude Code test hooks (now key on `make tests` + an
  `ALL CHECKS PASSED` banner), `compiler/PINS.md`, `opensnes_build.yml`,
  `lint_commits.py`, `abi_lint.md`/`memory_routing.md`, and the `ROADMAP.md`
  test-suite sections; `STRUCTURAL_DEFECTS.md` D1 marked resolved by the luna
  migration. luna is the sole automated test backend.

## [0.21.0] — 2026-06-21

Two headline efforts: a new **`fix32` fixed-point math module** and a full
**test-harness migration to luna** (a cycle-accurate native emulator). Plus
compiler `Kl` (32-bit) correctness fixes, the engine-review follow-ups, and a
procedurally-generated shoot-'em-up example.

### Added
- **`fix32` 16.16 fixed-point math** (chantier B5): `fix32Mul`, `fix32Div`
  (48-iteration long divide), `fix32Lerp`, `fix32Sin` / `fix32Cos`, the
  `snes/fixed32.h` header and inline helpers — backed by a new compiler **`Kl`
  (64-bit-class) return convention** for 32-bit results.
- **Easing LUTs** (chantier B6): `ease_in_quad` / `ease_out_quad`.
- New examples: **`fix32_orbit`** (B5 capstone), **`aim_target`** (fix32Cos/Sin
  alongside 8.8), and **`shmup_1942`** — a procedurally-generated vertical
  shoot-'em-up (cellular-automata archipelago + autotile resolver, vertical
  auto-scroll, 8-enemy spawn pool, AABB collision, BG3 HUD).
- `fadeOut` / `fadeIn` promoted into `snes/console.h`.
- **luna test harness** (`testing/`, Python): `make tests` runs corpus
  liveness coverage + full-corpus visual regression (56 examples, keyed on luna's
  cross-arch-stable `--print-fbhash`) + functional probes (scripted input → WRAM
  via `--assert`) + audio checks (`--audio-out` + SPC voices) + WRAM-state
  regression (`wram-trace`) + VRAM/ARAM content + decoded sprite structure + the
  SDK `SNES_ASSERT`/WDM assertion oracle (`--wdm-out`).
- `scripts/install-luna.sh` — fetch + SHA-256-verify the pinned luna binary
  (v0.3.0); honours `$LUNA_BIN` for a local build.
- Re-homed compile-time checks off the removed emulator submodule:
  `devtools/compiler-tests/` (cc65816 C→ASM pattern checks, `make test-compiler`,
  declarative `.checks` DSL) and `devtools/cyclecount/bench.py` (cycle-count
  benchmark, `make bench`).

### Changed
- `dmaCopyVram` / `dmaCopyCGram` read the source bank from the caller's `Kl`
  pointer — DMA sources (and map data) can now live outside bank $00.
- Test harness migrated to **luna**: removed the `tools/opensnes-emu` submodule
  (snes9x libretro WASM core + Node runner + vendored Mesen2) and the
  dual-baseline (`.bin` / `.mesen2.bin`) scheme. CI drops emsdk / WASM build /
  Node-core / Mesen2 / xvfb / the ubuntu-22.04 pin. luna runs SA-1 / Super FX /
  DSP-1 natively, so the chip-ROM Mesen2 side channel is gone.
- `hdma_wave` moves its 7 KB tables out of `main.c` (bank $00 hygiene).
- Docs swept off snes9x/Mesen2 onto the luna harness; `KNOWN_LIMITATIONS.md`
  "snes9x can't detect the GSU" entry resolved (luna runs it natively).

### Fixed
- **Compiler `Kl` (32-bit) codegen**: `__mul32` alias dropped the bank byte
  (broke pointer / board indexing); `qbe` `Kl` shift-by-constant now spills
  `low_orig` before the `asl` chain; `mul32` / `div32` export fixes (the
  `tcc_[us]divmod32` alias trap, spurious `.EXPORT` in FREE sections).
- **Map data outside bank $00** (chantier B1, first milestone): the map-scroll
  path honours the layer bank, so large maps no longer silently read garbage.
- `oamSet` signature corrected in `compiler/ABI.md` (P0-1), now guarded by a
  doc-drift check.
- SA-1 SIWP/CIWP power-on polarity documented (kept `$FF`; P1-3).
- `shmup_1942` rendering fixes (bullet spawn / reach-top, BG scroll direction,
  enemy sprite V-flip).

### Performance
- `shmup_1942` writes player / bullet OAM directly, dropping per-frame `oamSet`
  overhead and fixing scroll lag.

## [0.20.0] — 2026-05-17

Chantier A1-followup — `long` arithmetic flows through 32-bit Kl
codegen end-to-end. Closes the silent-truncation hole left by
chantier A1 (v0.17.0): `int = 2`, `long = 4` shipped the SIZE alignment,
but cproc kept mapping 4-byte non-float to QBE class `'w'` (Kw,
16-bit), so every `long` operator was being silently truncated to
16 bits. The five documented reproductions — `(s32)40 << 16`
folding to zero, `s32 *= s32` routing through `__mul16`, etc. — are
now all closed.

Beyond the chantier, the commit-message linter was simplified: the
first-letter-of-description case check was overkill (Conventional
Commits doesn't mandate case) and just made external contributors
fight regex exceptions for acronyms like `OAM` or `A1-followup` for
no real win. Dropped entirely.

### Compiler

- **chantier A1-followup (cproc `c755269`, qbe `58ab12a`).** Cproc
  flips `qbe.c:215`: 4-byte non-float types return QBE class `'l'`
  (Kl) instead of `'w'` (Kw). QBE's w65816 backend gains the Kl
  handlers that were missing before this release — Kw paths existed
  for pointers (A6 chantier) but never for the rest:
  - `Oand`, `Oor`, `Oxor` Kl: independent low + high half operations.
  - `Oneg` Kl: two's complement on 32 bits with carry propagation.
  - `Oshl`, `Oshr`, `Osar` Kl: cross-half `asl`+`rol` (or `lsr`+`ror`,
    or `cmp #$8000`+`ror`) bit-by-bit for the 0 < cnt < 16 zone;
    XBA shortcut for cnt ≥ 8 within the high-half-only zone.
  - `Omul` Kl via `__mul32`: 10 hardware 8×8 partial products
    (4 for the full `a_lo * b_lo`, 3 each for the low-16 of the two
    cross terms). Constant-folding shortcuts for `*0`, `*1`,
    `*2^k`.
  - `Odiv` / `Oudiv` / `Orem` / `Ourem` Kl via `__sdivmod32` /
    `__udivmod32`: 32-iteration restoring shift-subtract,
    dividend-doubles-as-quotient trick. Signed wrapper handles
    abs() + sign restore (C99 truncation toward zero). Constant
    fast path for `/1` (identity copy) which cproc emits for every
    `u8*` ptrdiff.
  - 12 `Ocmp*l` (eq/ne/slt/sle/sgt/sge/ult/ule/ugt/uge) Kl:
    cascade high-half compare → low-half on equality. The high
    test honours signed vs unsigned per opcode; the low test is
    always unsigned because the low half is the less-significant
    chunk once the high half has decided the sign.
  - `Oextsw`, `Oextuw` Kl: already shipped in A6+A7; no change.
- **`can_be_frameless` Kl gate.** Any Kl temp in a function forces
  a real local frame. The pre-fix alias / dead-store / dead-retval
  shortcuts were Kw-only (a single 16-bit slot) and would have
  landed the high half of any Kl pair on top of the JSL return PCH,
  reproducing the `framesize=0 + Kl` synthetic bug detected during
  the chantier's Session 3-5 IR tests.

### Library

- **`lib/source/mul32.asm` and `lib/source/div32.asm` (new files).**
  Runtime helpers for the truncated 32-bit multiply and the
  signed/unsigned 32-bit divmod. Pinned to `BANK 7 FREE` so the
  ~500 bytes don't displace const strings out of bank 0 in the
  tighter examples. Linked unconditionally via `make/common.mk`
  (`MUL32_OBJ`, `DIV32_OBJ`) after the C objects, so cproc-emitted
  SUPERFREE sections claim bank 0 first.

### Build / CI

- **`devtools/lint_commits.py`: drop case-of-first-letter check.**
  The lowercase-first rule was an Angular convention, not from
  the Conventional Commits spec. Enforcing it just made contributors
  fight regex exceptions for every acronym / chantier identifier
  (`OAM`, `C99`, `A1-followup`, `A6.13`, ...) without buying
  anything real. 30 lines and 2 regexes deleted. `.claude/rules/commits.md`
  updated to match.

### Tests

- **Baselines refreshed for hdma_helpers + sa1_starfield.** The
  post-flip codegen shifted code sizes enough to cause a per-scanline
  HDMA timing artifact in these two examples (1581-pixel and
  similar drift respectively). The lib/example asm for these paths
  contains no `__mul32` / `__[s]divmod32` calls — the diff is a
  code-size shift propagating to frame timing, not a math bug.
  55 other `.meta` files updated to record the new ROM SHAs (all
  visually within tolerance).

### Documentation

- **`compiler/ABI.md`** — Type-sizes table gains an IR-class column.
  Pointer row corrected (`8 in IR` → `4`, post-A6+A7). `long / s32 /
  u32` annotated Kl with pointers to the backend handlers. The
  32-bit return values section rewritten to reflect actual conventions:
  compiler-generated `long`-returning functions convey only A=low
  across the call (latent issue), runtime helpers use named scratch
  slots (`mul32_hi`, `div32_qh`, `div32_rl`, `div32_rh`).
- **`KNOWN_LIMITATIONS.md`** — `int`/`long` entry now covers both
  sizes (A1) and semantics (A1-followup). Pointer entry 🟡 → 🟢
  (A6 already shipped in v0.19.0). New 🟡 entry calls out the
  latent C-function-returning-long high-half loss; mitigation today
  is "don't write that pattern".

### Tooling / Infrastructure

- **`compiler/PINS.md` bumped** to cproc `c755269` (12 patches, was 11),
  qbe `58ab12a` (49 patches, was 42). New `fix/a1-followup-long-kl`
  branch on the cproc fork carries the one-line class flip; the
  qbe branch (still `fix/a6-a7-leaf-opt-kl-frameless`) gained 7
  patches: bitwise/shift/mul/div Kl handlers, 12 compare cascade,
  `can_be_frameless` Kl gate, and the post-flip /1 / pow2 perf
  shortcuts.

---

## [0.19.0] — 2026-05-15

Chantier A6+A7 — full 24-bit pointer ABI + Kl pair lowering. The QBE
w65816 backend now treats pointers as 4 bytes (24-bit address +
1 pad) end-to-end instead of the legacy 8-byte Kl slot. cproc was
already aligned on `int = 2`, `long = 4` (chantier A1, v0.17.0); this
release completes the ABI by closing the pointer-size cascade that
A1 deliberately left for a dedicated chantier. Subsumes catalogue
defects B1 / B2 / B3 / B4 (the bank-`$00`-strangled chip-ROM and
mode-7 cases all stem from the 16-bit-pointer assumption in lib ASM).

Beyond the chantier, this release ships a three-layer defensive
infrastructure against the kind of retrofit miss that produced the
post-merge `hdma_gradient` regression: a build-time ASM↔C-signature
ABI lint, five runtime probes via mesen2-rpc, and documented
opt-out conventions. The published documentation site nav was also
broken (empty sidebar + TOC) — caused by missing jQuery/clipboard
script tags in the custom Doxygen header; fixed here.

### Compiler

- **chantier A6+A7 (cproc `6bdd923`, qbe `179676e`).** Cproc reduces
  pointer storage to 4 bytes (`type.c`: `mkpointertype` size/align
  8/8 → 4/2). QBE's w65816 backend adds full Kl pair lowering: 4-byte
  data-section emit (`dtype_size[DL]`), byte-accumulator param loading
  in `w65816_abi` (A6.10), Kl pair add/sub with carry/borrow
  propagation (A7.5), Kl pair load/store (A7.3/4), indirect-call bank
  byte preservation (A6.6/9/11) with large-frame indirect addressing
  (A6.8 — already shipped in v0.18.0). The acache_invalidate fix in
  `emit_store_high` is load-bearing: every `arr[i]` loop in the SDK
  was freezing at index 0 because Oextuh-Kl left the A-cache tagged
  stale across the high-half store. Diagnosed via Mesen2 step-through
  on `text/hello_world` (single-step until the loop counter showed
  `$AD17`, traced the codegen back to one cache-set without
  invalidate).

### Library

- **Lib ASM pointer-ABI rework (3 sites).** The lib hand-ASM helpers
  that take `u8 *` params have updated stack offsets and now read the
  bank byte directly from the new 4-byte pointer at offset +2 instead
  of the legacy `cmp #$80` heuristic. Sites: `lib/source/map.asm`
  `mapLoad` (mapscroll / slopemario / tiled / mapandobjects fixed),
  `lib/source/hdma.asm` `hdmaSetup` (gradient_colors / parallax_scrolling
  / transparent_window / window fixed), `lib/source/dma.asm`
  `dmaCopyVramMode7` (mode7_perspective fixed). 9 examples back to
  visual-regression-passing under the new ABI.

### Build / CI

- **`BANK0_FAIL_THRESHOLD` 16 → 8** (`make/common.mk`). The 4-byte
  pointer push at every lib call site burns 2 bytes of ROM per
  pointer-arg per call relative to the pre-A6 16-bit ABI. The three
  most pointer-heavy examples (likemario, tetris, mapandobjects)
  consume enough extra const space that the previous 16-byte
  ratchet failed the build. The new 8-byte threshold sits just below
  the new minimum (12 bytes free) — clawing it back to 16 is a
  follow-up chantier (lib code-size optimisations or routing the
  canonical force-emit anchors to a non-bank-`$00` section). See
  `.claude/rules/bank0_budget.md` for the full policy.

### Tests

- **`basics_random` baseline regenerated.** The example seeds its
  PRNG in `consoleInit()` from `REG_OPHCT | (REG_OPVCT << 8)`. A6's
  compiled-code-size shift moves the cycle at which the read happens,
  which deterministically rolls the seed. New baseline captures the
  new seed's sequence — no example bug captured (both pre- and
  post-A6 render correct rand() output, just from different starting
  seeds). Per `BASELINES.md`, this is the canonical
  rom_sha256-drift-signal regeneration.

### Tooling / Infrastructure

- **`compiler/PINS.md` bumped** to cproc `6bdd923` (11 patches, was 10),
  qbe `7a7f77f` (42 patches, was 36). The qbe count grew because the
  v0.18.0 hardening (open_memstream removal, macOS arm64 SIGBUS fix,
  Windows MinGW `__has_include` guard, diagnostic crash handler) plus
  the chantier A6+A7 atomic commit and the post-merge `leaf_opt` Kl
  frameless fix add 6 patches between the two pre- and post-A6 SHAs.

### Library

- **`lib/source/hdma.asm` post-merge retrofit (commit `c5689f5`).**
  `hdmaSetupBank` and `hdmaSetTable` were missed in the A6.12 lib
  retrofit pass. Their stack-offset reads still assumed the legacy
  2-byte pointer layout, which under the new 4-byte ABI sent
  `hdma_gradient` into a frozen state (gradient never animated under
  the **A** button input). Offsets shifted by +2 in `hdmaSetupBank`,
  channel offset by +2 in `hdmaSetTable`, and the bank-byte read
  switched to an explicit `lda 7,s` instead of the pre-A6 heuristic.
  Diagnosed by visual diff on the live ROM in Mesen2 — caught after
  the A6+A7 main merge, before users hit it.

### Tooling / Infrastructure

- **`devtools/check_asm_abi.py` — build-time ABI lint.** Parses C
  signatures in `lib/include/snes/*.h`, computes expected `lda N,s`
  offsets under the cc65816 L-to-R + post-A6 4-byte-pointer ABI, and
  flags any `lda N,s ; commentNamingParam` whose offset disagrees.
  Catches the same class of bug as the hdma_gradient regression
  *before* it reaches Mesen2. Wired into `make lint-asm-abi` and
  `make lint`. The lint is also prologue-aware: `phb` shifts the
  arg base by +1, `phx`/`phy` by +2 (16-bit mode assumed), so
  functions saving extra registers are still verified instead of
  skipped. 68 functions covered today (up from 0 — they were
  previously classified as "custom CC, skip"). The `phd` instruction
  is the canonical marker for legacy PVSnesLib R-to-L conventions
  and remains skipped; a file-level `; lint-asm-abi: skip-file`
  marker covers the one file that uses the legacy ABI without
  `phd` (audio.asm). Full policy in `.claude/rules/abi_lint.md`.

- **`tools/opensnes-emu` — 5 functional probes via mesen2-rpc.**
  Runtime behavioural assertions complementing the static lint. Each
  probe loads a ROM in mesen2-rpc, runs N frames, and asserts on a
  specific lib effect:
  - `hdma.test.mjs` — DMA channel 6 DMAP/BBAD configured for HDMA
    after `hdmaSetupBank` runs.
  - `oam.test.mjs` — `simple_sprite` OAM entry at $7E:0300 has
    X=112, Y=95 (96-1 for the SNES PPU Y+1 quirk), tile=$10.
  - `dma.test.mjs` — `dmaCopyVram(font_tiles, 0, 144)` round-trips
    bytes ROM→VRAM byte-for-byte.
  - `cgram.test.mjs` — `dmaCopyCGram(bg_palette, 0, 4)` round-trips
    ROM→CGRAM.
  - `scroll.test.mjs` — `bgSetScroll(0, 0, 208)` writes the right
    arg to `bg_scroll_y[0]`, exercises a 3-arg-mixed-width signature.

  The probes share a `spawn-mesen.mjs` harness and run on TCP 9930
  one at a time (`--test-concurrency=1`).

- **`devtools/check_asm_abi.py` shift-aware extension.** Before this
  release the lint skipped every function whose prologue saved extra
  registers (`phb`, `phx`, `phy`, `phd`) by marking them `custom_cc`.
  Most of those 65 skipped functions actually use the standard
  cc65816 ABI — they just save the data bank or X/Y. The lint now
  tracks prologue pushes, adds the cumulative shift to the arg base,
  and verifies the offsets normally. `audio.asm` opts out via a
  file-level marker because it uses the legacy PVSnesLib R-to-L
  1-byte-packed convention. Coverage net: ~186 → ~254 functions
  verified, 22 explicitly skipped (audio.asm whole file), 128
  internal helpers with no public signature.

### Documentation

- **GitHub Pages nav + per-page TOC restored.** The published site
  at `k0b3n4irb.github.io/opensnes` had an empty left sidebar and
  empty TOC. Root cause: Doxygen 1.13's default header sources
  `jquery.js`, `dynsections.js`, and `clipboard.js` automatically,
  but the custom `docs/header.html` was dropping those tags
  silently. The inline `$(function(){initNavTree(...)})` then hit
  `$ is not defined`, JS halted, the sidebar container stayed empty.
  Fixed by sourcing the three scripts explicitly. The doxygen-awesome
  companion scripts (`darkmode-toggle.js`, `fragment-copy-button.js`,
  `paragraph-link.js`) had the same problem and are also now sourced.
  Validated end-to-end via jsdom probe: `#side-nav` content grew
  from 207 chars (empty container) to 10 486 chars (58 anchor links).

- **`docs/mainpage.md` — 8 missing tutorial `@subpage` refs added.**
  `tutorial_colormath`, `tutorial_dma`, `tutorial_hdma`, `tutorial_math`,
  `tutorial_mode7`, `tutorial_mosaic`, `tutorial_sram`, `tutorial_window`
  existed on disk but never appeared under the "Tutorials" mainpage
  section; they were flat top-level orphans in the nav. Now 18/18
  tutorials nest correctly.

- **`docs/EXAMPLES_BY_CATEGORY.md` and `docs/LEARNING_PATH.md` —
  broken `examples_enhancement_*` refs fixed.** Four IDs
  (`_sa1_hello`, `_sa1_starfield`, `_superfx_hello`, `_superfx_3d`)
  pointed to pages that never existed; the actual targets are under
  `examples_memory_*` and `examples_graphics_effects_*`. Eleven
  example pages that existed on disk but were never referenced are
  now `@subpage`'d: `aim_target`, `random`, `scene_stack`, `timer`,
  `controller`, `mapscroll`, `tiled`, `snesmod_music_hirom`,
  `snesmod_music_large`, `dynamic_metasprite`, plus the `superfx_3d`
  rename.

- **`docs/doxygen_md_filter.py` — auto-`@subpage` of child READMEs.**
  When the filter processes a `README.md`, it now scans for sibling
  sub-directories with their own `README.md` and injects `\subpage`
  directives at the end of the rendered page. This means category
  hubs (`examples_audio`, `examples_basics`, etc.) automatically
  become parents of their child example pages in the nav tree
  without manual edits per file. Top-level orphan count: 41 → 5
  (Mainpage, Topics, Classes, Files, Todo — all legitimate Doxygen
  built-ins).

- **`docs/Doxyfile` — `*/README_TEMPLATE.md` excluded.** Was leaking
  as a phantom `[Example Name]` top-level page in the nav.

- **`lib/include/snes/audio.h` — legacy ABI `@warning` block.**
  The 26 functions in `lib/source/audio.asm` use PVSnesLib's
  right-to-left push + 1-byte-packed u8 args, not cc65816's
  left-to-right + 2-byte-slot ABI. Multi-arg and pointer-taking
  audio functions called from C operate on garbage. Zero examples
  call this API today (SNESMOD is the working audio path), so the
  bug class has been latent. The header now lists which functions
  work (zero-arg + single-u8-arg, by coincidence) vs which are
  broken, and points users at SNESMOD. Audio
  rewrite/shim deferred to a dedicated chantier when a caller
  surface appears.

## [0.18.0] — 2026-05-14

Function inlining + lib retrofit release. The compiler gains end-to-end
`inline` keyword support (chantier "function inlining"), plus deferred
asm emission with consumption-aware standalone suppression that makes
C99 cross-TU inline patterns work end-to-end. Sixteen lib helpers are
retrofitted to use the new inline path — 55 examples now inline
`setScreenOn()`, 22 inline `setScreenOff()`, plus scattered wins on
`fixCos`, `textSetPos`, `colorMathInit/Enable`, etc.

Total cycle reduction vs PVSnesLib+816-opt improves from **−29.1 %**
(v0.17.0) to **−32.2 %**. The previously-regressing `call_chain` bench
recovers from +31.9 % to −59.6 % vs PVSnesLib+opt. The catalogue's A4
(oamSet perf cliff) is acknowledged RESOLVED — fix actually shipped
2026-03-03 via tactical ASM rewrite (commit `39dbff8`) but the doc
hadn't been updated. B4/B6/D1 also receive partial-shipped status
updates after a full catalogue audit. No public API breakage.

### Compiler

- **Function inlining end-to-end (chantier "function inlining").** The
  C `inline` keyword now drives a real qbe inline pass. cproc forwards
  the keyword as a QBE IR linkage hint
  (`Lnk.inline_hint`); qbe's new `inline.c` records each eligible
  callee's body during the per-function pipeline and splices it into
  caller IR at every direct call site. Eligibility heuristic:
  linear-flow (no phi, no conditional jumps), no nested `Ocall`, no
  `Oalloc*`, ≤ 8 IR instructions (overridable via
  `CC_INLINE_MAX_INSTR=N` env var). The bench's `helper(helper(x))`
  pattern was the motivated target — its previous +31.9 % regression
  becomes a −59.6 % win once `helper` is marked `static inline`.
  Reference: `compiler/qbe/inline.c`, qbe SHAs `13d9b14`, `29b0941`,
  `77d07a0`. 410/410 quick suite green throughout.

- **Deferred asm emission + consumption-aware standalone suppression
  (cross-TU enabler).** The earlier inline ship only worked within a
  single TU (user `static inline` helpers in their own .c file). For
  lib helpers defined in a header to inline at example call sites, the
  body needs to reach the inline pass without the linker seeing
  duplicate symbols. Implementation: cproc/decl.c always emits inline
  bodies into IR (drops the C99-inlinedefn-based skip);
  qbe/main.c buffers each function's asm in an `open_memstream` buffer
  during the per-function pipeline; qbe/inline.c tracks
  per-fn `n_direct` / `n_inlined` / `n_declined` / `n_indirect`
  consumption counters; `flush_pending()` skips the standalone in two
  cases — (a) every direct caller in this TU inlined and no indirect
  refs, or (b) the function isn't used in this TU at all
  (header-only inclusion). A canonical TU forces the standalone via a
  data-section indirect reference (`void(*const force_emit)(...) = fn;`).
  Reference: `compiler/qbe/main.c`, `compiler/qbe/inline.c`,
  qbe SHA `988073d`, cproc SHA `42a5c46`.

- **`CC_INLINE_MAX_INSTR` default bumped 8 → 16 (qbe `2eb9f53`).**
  Opens wave 4 candidates (`textSetPos` 10, `fixCos` 11,
  `colorMathEnable` 14). Dormant for the 12 helpers shipped with the
  ≤ 8 cap. No measurable bank-$00 ROM regression.

- **A6.8: large-frame indirect addressing + Kl slot widening
  (qbe `4aa4989`).** Standalone prerequisite for the in-flight A6+A7
  atomic patch (full pointer ABI, parked on
  `wip/a6-a7-atomic-v3`). Adds an indirect addressing fallback for
  functions whose stack offsets exceed the 8-bit `<N>,s` cap, and
  widens Kl temp slots to 4 bytes. Not user-visible in v0.18.0; lays
  the groundwork.

### Library (perf retrofits)

Sixteen lib helpers now ship with the C99 `inline` pattern. Every TU
that includes the right header inlines the body at direct call sites;
the canonical `.c` file emits one standalone fallback for fn-pointer
callers. Per-call overhead drops from ~28 cycles (JSL + RTL + prologue
+ epilogue) to zero.

- **Wave 2 (`ebcf428`):** `getBrightness`, `mosaicInit`,
  `hdmaWaveSetSpeed`, `scopeCalibrate`, `colorMathInit`,
  `colorMathDisable` — 6 helpers, ~28 cycles each per call, 2 with
  active example callers (scopeCalibrate × 1, colorMathInit × 1).
- **Wave 3 (`98387fd`):** `setScreenOn` (the big win — **55** example
  callers), `getFrameCount`, `gsuInit`, `scopeSetHoldDelay`, plus the
  static-inline of `mosaic_update_register` collapsing 5 intra-TU
  callers. Saves ~1736 cycles across the SDK on the dominant
  setScreenOn path.
- **Wave 4 (`85416eb`):** `textSetPos`, `fixCos` (+ paired `fixSin`),
  `colorMathEnable` — the 9-14 IR-instr range opened by the threshold
  bump. ~112 cycles saved across 3 examples (random, aim_target,
  transparency).
- **Wave 1 was `setScreenOff`** (already in the deferred-emit ship,
  `2b4e2f8`) — 22 example callers, the first symbol exercised end-to-end.

Total: ~2700+ cycles saved across the SDK at typical example call
sites. The pattern (`extern u8 state;` in header + `inline void
fn(...)` body + `void(*const force_emit)(...) = fn;` in canonical .c)
is reusable; an audit documents
when to retrofit and when to skip.

### Performance

- **Cycle benchmark TOTAL: 1341 → 1282** (-4.4 % vs v0.17.0).
- **vs PVSnesLib+816-opt total: -29.1 % → -32.2 %** (improvement of
  +2.3 percentage points).
- **`call_chain` recovered**: 62 → 19 cycles, going from
  +31.9 % vs PVSnesLib+opt to −59.6 % (a 91-point swing on the
  benchmark's previously-worst case).
- **`helper` standalone eliminated post-deferred-emit**: counted as
  0 cycles in the table with a (†) footnote — its body lives
  exclusively inside `call_chain` after the inline splice. ROM-size
  win (~6 bytes per fully-inlined helper).

The wins concentrate on:
- direct-call elimination at user call sites (every `setScreenOn()`
  collapses to two register writes)
- dead-standalone removal (fully-inlined helpers don't bloat ROM)
- `call_chain`-shaped patterns (small wrapper around a small wrapper)

### Docs / Catalogue

- **A4 oamSet perf cliff RESOLVED 🟢** (commit `5fdad3b`). The fix
  actually shipped 2026-03-03 (commit `39dbff8`) via ASM rewrite in
  `lib/source/sprite_oamset.asm` — framesize dropped from 158 to 0.
  Catalogue + `KNOWN_LIMITATIONS.md` had 2.5 months of drift; both
  updated to reflect reality.
- **B4 (`hdmaSetup` hardcodes bank $00) → 🟡 partial** (commit
  `6db13fc`): `hdmaSetupBank()` shipped, 1/5 HDMA examples migrated.
- **B6 (no atan2/sqrt/pow) → 🟡 partial**: `sqrt16`, `atan2_8`,
  `fixSqrt` shipped (algorithmic, not LUTs as originally proposed,
  but functional). `pow_lut` is the remaining gap.
- **D1 (snes9x doesn't detect GSU) → 🟡 partial**: Mesen2 visual
  regression phase shipped and CI installs Mesen2 unconditionally
  (ubuntu-22.04 ABI match + xvfb for headless). The "fail-build if
  Mesen2 unavailable" criterion is met for CI; local dev still skips.
- **Function inlining audit + assessment docs**: full Phase 0/1
  audit before implementation, post-mortem on the C99 strict pattern
  attempt, then the unblock when the cproc/QBE deferred-emit chantier
  shipped.
- **Wip/* branch policy** (`060dd93`): squash-merge then delete.
  Documented in `.claude/rules/release.md` after a cleanup pass found
  5 stale `worktree-agent-*` branches + 1 `backup/develop-pre-reword-*`
  living forever.
- **Bench re-baselined twice** (`ccaf9c7` post-v0.17.0, `022572d`
  post-deferred-emit). `docs/BENCHMARK.md` reflects the
  −32.2 % current state with full per-function breakdown.
- **A6+A7 chantier audit phase complete** (multiple docs commits):
  the in-flight full-pointer-ABI chantier has its 9-site atomic patch
  plan, the empirical findings of two implementation attempts, and a
  replay script. Parked on `wip/a6-a7-atomic-v3` for the focused
  session that needs Mesen2-debugger access to close the residual 46
  failures.

### Tooling / Infrastructure

- `compiler/PINS.md`: bumped to qbe `5c23467` (40 patches, was 31)
  and cproc `42a5c46` (10 patches, was 8). Patch count grew across
  the function-inlining + deferred-emit chantier; trend opposite of
  catalogue A5's "shrink toward upstream" goal but the patches are
  load-bearing for the perf wins.

### Build & CI (cross-platform unblock)

Three pre-existing CI failures resolved end-to-end in the same session
that closed the v0.18.0 release. The Linux + Functional Tests jobs
were already green; macOS arm64 and Windows MinGW had been red for
many commits. All four jobs now green on the release tip.

- **`open_memstream` dependency removed (qbe `eaf6116`).** The earlier
  deferred-emit chantier bufferised each function's asm output through
  `open_memstream` (POSIX 2008). MSYS2's UCRT does not ship the call,
  which broke the Windows qbe build before any lib compile ran.
  Redesigned as a 2-pass parse: pass 1 (in the parse callback) runs
  SSA cleanup + `inline_record` and collects every Fn; pass 1.b runs
  `inline_check` module-wide so consumption counters see every TU
  caller; pass 2 finalises and emits, skipping fully-consumed inline
  bodies. The w65816 backend writes `w65816_alloc_size[]` /
  `w65816_alloc_slots` globals in abi0 and reads them at emit time;
  the new abi0 snapshots the per-fn state into a side list and emit
  restores it, since the 2-pass model separates abi0 from emit by
  many other functions' processing. Output is byte-identical to the
  previous design across the lib and every example.

- **macOS arm64 SIGBUS fixed (qbe `444edea`).** `parsedat` declared
  `Dat d` on the stack and fired the `DStart` callback before
  `d.isref` / `d.u.ref.name` were written, so those bytes carried
  stack garbage. The OpenSNES `data()` callback's `inline_record_dat_ref`
  lookup then dereferenced a junk pointer at `r->n_indirect` (offset
  108 in `InlRec`). Linux x86_64 / aarch64 typically saw zero bytes
  there so the surrounding `if (d->isref && d->u.ref.name)` test
  failed harmlessly; macOS arm64's stricter stack hygiene produced
  reliable SIGBUS when compiling `background.c`. Fix gates the call
  on `d->type != DStart && d->type != DEnd` so the `isref` byte is
  only trusted once parsedat has written it. Diagnosed with a
  SIGBUS/SIGSEGV crash handler added in qbe `4de6a97` that dumps
  `backtrace_symbols_fd()` output — pinpointed the crash site without
  arm64-Apple hardware.

- **Windows MinGW build fix (qbe `5c23467`).** The diagnostic handler
  used `<execinfo.h>`, which is glibc + Apple libsystem only. MinGW
  does not ship it, so the Windows qbe build aborted before any lib
  compile reached the cproc segfault retry. The handler is now guarded
  behind `__has_include(<execinfo.h>)` so it compiles out on Windows;
  Windows crashes continue to be diagnosed via
  `msys2_cproc_diagnostic.yml` + the retry loop in
  `opensnes_build.yml`.

## [0.17.0] - 2026-05-09

Compiler & runtime hardening release. Five structural defects from
the post-audit catalogue (`.claude/STRUCTURAL_DEFECTS.md`) close in
this version (A1, A2, A3, E1, E2), one new lib API ships (B6 — sqrt
and atan2), and the build infrastructure gains two permanent guard
rails (NMI/WRAM port race lint, hard cycle-count CI gate). Three
🔴 silent failures from the catalogue downgrade to 🟢 (caught at
build time). Public API is unchanged across the upgrade.

### Compiler

- **`volatile` is preserved through the cproc → QBE pipeline
  (chantier A2).** Pre-A2 cproc literally discarded the
  `QUALVOLATILE` qualifier with `(void)(tq & QUALVOLATILE);` and a
  `TODO` comment. As a result every C `volatile` load/store entered
  QBE IR as a plain operation, and the load-forwarding pass coalesced
  redundant volatile reads through value-numbering — a silent
  miscompile that violated the C standard's "each access is a side
  effect" volatile semantics. Concrete pre-fix symptom:

      volatile unsigned short timer;
      unsigned short read_twice(void) { return timer + timer; }
                                              /* MUST emit 2 loads */

  Pre-A2 emitted `lda timer; sta cache; clc; adc cache` (1 load +
  1 cached read). Post-A2 emits two distinct `lda timer` loads as
  the standard requires.

  Fix touches three submodules: cproc threads `QUALVOLATILE` through
  `funcload`/`funcstore` and emits a `volat` IR keyword via a new
  `funcinst_volat` helper; QBE's `Ins` struct gains a `volat` field,
  the parser recognises a `Tvolat` token, and `loadopt` /
  `promote` / `gcm` skip volatile-tagged instructions; the
  opensnes-emu test fixture's `volatiles` phase now asserts load /
  store counts on `test_volatiles.c` rather than just compilation
  success. PINS.md lists 8 cproc patches and 29 qbe patches now.
  KNOWN_LIMITATIONS, CLAUDE.md, the compiler/new_example rules, and
  compiler/ABI.md updated to remove the historical "use globals
  instead of `volatile`" warnings — the lib still favours globals
  for NMI handshakes for cycle-cost equivalence, not because
  `volatile` is broken.

- **`int` is now 16 bits, `long` is now 32 bits on cc65816 (chantier A1).**
  cproc's IR was inherited as a host-target compiler with
  `sizeof(int) = 4` and `sizeof(long) = 8` hardcoded — wrong for a
  16-bit CPU. The QBE w65816 backend already treated these classes
  as 16/32-bit at emit time (per the `d929b94` patch's class `'l'`
  reinterpretation), so cproc's IR sizes were inconsistent with
  reality. Aligned in `compiler/cproc/type.c` (4 lines, 7 cproc patches
  total now). Bare `int counter` no longer silently produces 32-bit
  arithmetic — a documented `KNOWN_LIMITATIONS` 🟡 closes to 🟢. The
  benchmark suite shows `loop_sum` improved by 5 cycles per iteration
  (the only function in the suite using bare `int`); other functions
  are unchanged because the SDK convention is `u16` everywhere.
  Pointer size deliberately stays at 8 — its companion fix is the
  separate chantier A6 (pointer ABI + bank-byte preservation) tracked
  in the structural-defects catalogue. `compiler/PINS.md` now lists 7
  cproc patches; submodule bumped to `7f26c16`.

### Tests

- **Visual baselines for `basics/random` and `superfx_3d` regenerated** —
  both already documented as timing-fragile in `BASELINES.md`. The
  cproc compiler change shifts emitted instructions slightly, which
  cascades to a different RNG seed at frame 120 (random) and a
  slightly different rotation angle (superfx_3d). Pixel comparison
  catches any rendering-pipeline regression as before; the new
  baselines pass byte-by-byte under the rebuilt parent. Submodule
  `tools/opensnes-emu` bumped to `c440825`.

### Performance

- **`WaitForVBlank` no longer sets `oam_update_flag` unconditionally** —
  the runtime's NMI handler already conditionally skips the OAM DMA
  when the flag is clear, but `WaitForVBlank` was setting the flag on
  every call, defeating the optimisation. Sprite-idle ROMs (text-only
  games, paused screens, splash frames) now save ~4.3 K cycles per
  frame (the cost of the unnecessary 544-byte OAM DMA). The contract
  is now: **callers that mutate `oamMemory[]` directly must set
  `oam_update_flag = 1` themselves.** Every OAM-mutating function in
  `lib/source/sprite.c` and the `oamSetFast` / `oamSetXYFast` macros
  in `lib/include/snes/sprite.h` already set it; the documented
  user pattern (per `KNOWN_LIMITATIONS.md` "Performance traps") is
  unchanged. See `templates/crt0.asm:1184+` for the updated function
  comment naming the new contract explicitly.

### Library

- **`<snes/math.h>` ships `sqrt16`, `fixSqrt`, and `atan2_8`
  (chantier B6).** The "where is the target relative to me, and how
  far?" surface every 2D action game leans on now lives in one
  module:
    - `sqrt16(n)` — bit-by-bit integer square root, ~80 cycles, no
      LUT, result bounded to 255 (fits in `u8`).
    - `fixSqrt(x)` — 8.8 fixed-point sqrt; delegates to `sqrt16`,
      4 fractional bits of precision (capped intentionally —
      raising it requires 32-bit shift currently broken under the
      QBE 32-bit codegen gap, catalogue chantier A7).
    - `atan2_8(dy, dx)` — 8-bit angle of the `(dx, dy)` vector in
      the same convention as `fixSin` / `fixCos` (0=+X, 64=+Y, …).
      65-byte LUT covers the first octant, symmetry handles the
      other seven, scale-invariant reduction prevents the internal
      16-bit divide from overflowing on any 16-bit input.

  The `atan2_8 → fixCos / fixSin` chain is the canonical pattern
  for projectile aiming, pursuit AI, and "rotate sprite to face X".

  `lib/source/hdma.c` was using a private static `isqrt()` for the
  iris-wipe radius — promoted to `sqrt16` (same algorithm,
  identical results). `make/common.mk` adds the transitive dep
  `_DEP_hdma := dma math_sqrt`, which means hdma-using examples
  pull only the small sqrt module rather than the full math runtime.

- **`math.c` split into `math.c` + `math_sqrt.c`** (post-B6
  hygiene). The hdma → math transitive dep would otherwise have
  dragged the full sine LUT (512 B), atan LUT (65 B), and
  arithmetic helpers into every hdma-using example, even when the
  caller only needed `sqrt16` through hdma. Six examples reclaimed
  ≈ 1721 bytes of bank-$00 free space each (e.g. `parallax_scrolling`
  5628 → 7349, `gradient_colors` 12324 → 14045). Five examples that
  listed `math` in `LIB_MODULES` without using it had the dead
  listing removed (`window`, `parallax_scrolling`, `hdma_gradient`,
  `transparent_window`, `gradient_colors`). Public `<snes/math.h>`
  surface unchanged — the resolver flattens
  `_DEP_math := math_sqrt` so `LIB_MODULES := math` still pulls
  sqrt as a transitive dep.

### Examples

- **`examples/basics/aim_target` — interactive showcase for
  `sqrt16`, `atan2_8`, and trig chaining.** Player diamond at
  screen centre, X target follows the D-pad. Each frame the
  example recomputes `dx`/`dy`, calls `sqrt16(dx² + dy²)` for
  pixel distance, calls `atan2_8(dy, dx)` for the 8-bit angle,
  then calls `fixCos`/`fixSin` on that angle to read back the
  unit direction vector. Live readout panel above the play area
  shows DX, DY, DIST, ANGLE, COS(ANGLE), SIN(ANGLE) — all the
  numbers update as the user moves the target. First example in
  the suite that exercises fixed-point math at all.

### CI / build infrastructure

- **NMI / WRAM data port race lint shipped (chantier E1).** The
  SNES WRAM data port (`$2180`-`$2183`) shares state between the
  main thread and the NMI handler; if main-thread code is
  mid-sequence on those ports and an NMI fires whose callback also
  touches them, the address pointer is silently corrupted and the
  main thread resumes writing to the wrong location with no error.
  KNOWN_LIMITATIONS flagged the trap with a 🔴 severity tag and
  documentation-only mitigation. Now caught at build time:
  `devtools/check_nmi_wram_race.py` parses each example's
  `combined.asm` + `*.c.asm` intermediates, walks the call graph
  from every NMI callback root (NmiHandler + DefaultNmiCallback +
  every symbol passed to `nmiSet`/`nmiSetBank`), takes the
  closure, and fails the build if any reachable function writes
  to `$2180-$2183`. Wired post-link in `make/common.mk` next to
  the BANK0 ratchet. Bypass per-build with `SKIP_NMI_RACE_CHECK=1`.
  Severity downgraded 🔴 → 🟢. Regression suite
  `devtools/test_check_nmi_wram_race.py` (6 cases) wired into
  `.github/workflows/lint.yml` as the new `nmi-race-tests` job.

- **Cycle-count CI gate promoted from soft to hard (chantier E2).**
  The gate shipped 2026-05-08 in soft / comment-only form
  (commit `98d5014`); after 24 h of operation the threshold design
  held up and is now hard. Two-armed thresholds:
    - **Total cycles** > 5 % regression → fail (broad-drift catch)
    - **Per-function** > 25 % AND > 50 cycles absolute → fail
      (pathological catch — the combined percent + absolute floor
      avoids small-routine noise)

  Override path: include `Cycle-Regression-OK: <reason>` as a
  trailer in any commit in the PR range. The workflow scans
  `git log <base>..<head> --format=%B`; if the trailer is present
  the gate exits 0 even on a breached threshold (the comparison
  is still posted as a comment with a "regression overridden"
  header so the trade-off is visible to reviewers). Trailer
  preferred over PR labels (audit trail in git history forever),
  over comment markers (no audit trail), over self-service
  bypasses (anyone with push access can write the trailer).
  `devtools/cyclecount/cyclecount.py` gains `--fail-on-regression`
  (with tunable `--total-pct-limit` / `--fn-pct-limit` /
  `--fn-abs-limit`).

### Tests

- **`[KNOWN_BUG]` markers retired and `--allow-known-bugs` dropped
  from CI (chantier A3).** The compiler-test phase carried 7
  stale `knownBug()` calls escaping assertions for "TCO not
  implemented yet" and "A-cache through pha not implemented yet".
  Investigation compiled each fixture and inspected the generated
  ASM: every optimisation the markers gated had already shipped
  (TCO via C.1 / C.2.1 / C.2.2; A-cache through pha audited
  working in C.6; lazy `rep #$20` emission active). The
  assertions were drifting behind the codegen, not anticipating
  future work.

  The `compute_across_call.*leaf_opt=1` assertion in
  `nonleaf_frameless` was actively wrong — that function MUST
  get `leaf_opt=0` because `sum` is live across the call (the
  `all_calls_are_tail()` gate at `compiler/qbe/w65816/emit.c:2882`
  correctly returns 0 for it). Rewritten to check
  `forward_with_work.*leaf_opt=1` instead.

  7 `knownBug()` calls converted to `fail()`. CI workflow's
  `--allow-known-bugs` flag dropped. Real regressions on TCO /
  A-cache / lazy rep now hard-fail. The MSYS2-segfault paths
  remain — they only fire on Windows / MSYS2 builds and are
  orthogonal to the optimisation gaps.

- **`test_volatiles` phase strengthened from a smoke check to
  semantic assertions** (companion to chantier A2). Three reads
  of `hw_status` must produce ≥3 `lda hw_status` instructions;
  four writes of `hw_data` must produce 4 stores; the
  read-modify-write helper must produce 2 reads + 2 writes
  balanced. Pre-A2 the QBE loadopt pass coalesced the reads
  silently, and the test never noticed because it only checked
  compilation succeeded.

### Fixed

- **`examples/games/tetris` HDMA gradient migrated from channel 7 to
  channel 6** — the example was writing directly to `$4370`-`$4374`,
  reusing the channel reserved by the NMI's OAM DMA path. The conflict
  was masked at runtime by `WaitForVBlank`'s unconditional flag set
  re-programming channel 7 every frame; with the perf change above
  removing that unconditional set, the latent contract violation is
  exposed. Migrated to channel 6, which the lib does not reserve.

### Maintainer / docs

- **Strategic-defects catalogue promoted to
  `.claude/STRUCTURAL_DEFECTS.md`** (was previously scratch in
  `/tmp` between sessions). The file tracks effort estimates, risk
  profiles, an interaction matrix, sequencing paths, and
  investigation logs for every defect that requires a deliberate
  multi-day chantier. Lives under `.claude/` because it's
  maintainer-internal operational planning, not user-facing
  documentation — contributors looking at the project's headline
  state still read `KNOWN_LIMITATIONS.md` and `ROADMAP.md` at the
  repo root for the public severity tags. CLAUDE.md gets a
  "Strategic Planning" section pointing at the catalogue.

- **`A6` (pointer ABI + indirect-call bank-byte preservation)
  partial implementation reverted with full investigation log.**
  Attempted `A6.1` (Ostorel CAddr → memory bank byte) +
  `A6.3` (indirect call read bank byte from slot+2). The fix
  passed 404/404 tests by coincidence: `A6.1` writes the bank
  byte to a memory location, but `A6.3`'s read targets a stack
  slot — the two are disconnected at the QBE Oload boundary
  (Oload is 16-bit only on the w65816 target). Tests passed
  because all framework callbacks land in bank `$00` thanks to
  SUPERFREE placement, so `lda #$00` and `lda slot+2,s` happened
  to emit identical-effect code. Reverted; root cause documented;
  the full A6 chantier requires a coupled A6.4 / A6.5 / A6.6
  bundle (cproc pointer 8→4 + QBE Kl class 24-bit load/store +
  ASM site audit) before any of it can ship safely.

- **New defect `A7` logged in the catalogue.** Surfaced during
  B5 (`fixed32` 16.16) investigation: the QBE w65816 backend
  truncates *every* 32-bit arithmetic operation to 16 bits
  silently. `Oadd`, `Osub`, `Oshl`, `Oshr`, `Oneg`, and the
  `loaduw → __mul16` lowering all emit a single 16-bit
  instruction with no carry / borrow into the high half. A1
  shipped `sizeof(long) == 4` in cproc IR but did not extend
  the QBE backend to actually do 32-bit arithmetic — storage
  is right, operations are wrong. The lib's own `fixDiv`
  (`lib/source/math.c`) is broken for any dividend > 127
  because of this; no shipped example exercises that path so
  the bug is currently latent. Validated runtime with a
  reproduction ROM displaying five `BUG` rows for the four
  synthetic cases plus the lib `fixDiv` direct hit. Catalogue
  entry has the full investigation, the reproduction ROM
  spec, and the proposed A6.4-style fix surface (slot widening,
  `__mul32` runtime, carry-aware Oadd/Osub).

- **Visual baselines for `basics/random`, `games/tetris`, and
  `graphics/effects/superfx_3d` regenerated** — all three are
  documented timing-fragile examples (RNG seeded by `frame_count`,
  gameplay-driven state, continuously-animated rotating cube), and
  the one-cycle shift in `WaitForVBlank` produces small frame-120
  visual deltas that exceed the 50-px tolerance. Pixel comparison
  catches any rendering-pipeline regression as before; the new
  baselines pass the rebuilt suite cleanly. Submodule
  `tools/opensnes-emu` bumped to `0931e1a`.

## [0.16.0] - 2026-05-07

Framework trilogy completed. The two remaining "framework opt-ins"
promised by `PHILOSOPHY.md` (alongside D.1 `gameloop` in v0.15.2)
ship in this release: `<snes/asset.h>` for typed background and
tileset bundles (D.2), `<snes/scene.h>` for a push/pop scene stack
(D.3). An audit-driven cohesion pass aliases the gameloop config
type to the new `Scene` type, defers scene init to the next VBlank
dispatch (closing a silent VRAM-overrun footgun), and drops a
parallel macro API that did not justify its surface.

Two compiler fixes shipped along the way: chantier C.5 padded DL/DW
static init data emissions to match `dtype_size` (which unblocked
typed struct values with pointer fields), and the C.7
JSL-in-conditional codegen bug was confirmed silently fixed by an
earlier QBE chantier — the workaround macro is gone. Chantier P3.2
closed four residuals from the sprite/text duplication audit
(orphan font header, duplicated size-table macros, unused
`oamDrawMetasprite` API, "legacy" → "internal" naming).

### Added

- **`<snes/asset.h>` + `asset` library module (chantier D.2)** —
  typed `BgAsset` / `GfxAsset` value form for full background and
  tileset bundles, plus `bgLoad()` / `gfxLoad()` runtime functions.
  Constructor sugar via `DECLARE_BG_ASSET(name, color_mode, map_size)`
  / `DECLARE_GFX_ASSET(name, color_mode)` that expand to the six
  `extern` declarations and a populated `static const`. Symbol-naming
  convention: `<name>_tiles` / `<name>_pal` / `<name>_map` (each with
  matching `_end` siblings). Replaces the previous "declare six
  externs, compute three sizes, thread eight positional parameters
  through `bgInitTileSet`" boilerplate with a single typed value.

- **`<snes/scene.h>` + `scene` library module (chantier D.3)** —
  push/pop scene stack with `sceneRun(initial)`, `scenePush(next)`,
  `scenePop()`. `Scene` is two function pointers (`init`, `update`).
  Init for the initial scene runs eagerly (matches `gameLoopRun`);
  init for pushed scenes runs at the next VBlank dispatch (full
  budget for DMAs). Static stack of 8 deep, silent no-ops on
  overflow / pop-from-bottom. Closes the framework opt-in trilogy.

- **`examples/basics/scene_stack`** — title → counter → pause overlay
  demo of the scene framework. ~120 LOC, exercises push/pop, eager
  vs deferred init, and shared state via a file-scope global.

### Changed

- **`GameLoopConfig` is now `typedef Scene` (audit H1)** —
  field-for-field identical structs unified. Source-compatible: every
  existing `GameLoopConfig cfg = { .init = ..., .update = ... }`
  keeps working via the typedef; new code is encouraged to use
  `Scene` directly for vocabulary consistency across the trilogy.

- **`scenePush()` no longer calls `init` synchronously (audit H2)** —
  the dispatcher in `sceneRun` now runs init right after
  `WaitForVBlank()` instead of inside the caller's `update` frame.
  This gives init's DMAs (palette, tiles, tilemap) a fresh ~33 K
  cycle VBlank budget. The initial scene's init keeps its eager
  pre-VBlank semantics so `consoleInit` / `setMode` / `setScreenOn`
  ordering still works as in `gameLoopRun`.

- **`examples/graphics/backgrounds/mode1` and
  `examples/graphics/backgrounds/mode1_bg3_priority` migrated to
  the typed `BgAsset` form (audit H3)** — the `BG_LOAD` /
  `GFX_LOAD` statement-form macros are dropped (one flavour, no
  fuzzy choice between two parallel APIs).

### Removed

- **`oamDrawMetasprite` from `<snes/sprite.h>` (chantier P3.2)** —
  was declared as a "legacy simple interface" with zero callers
  in the entire repository. Drops the symbol and the
  `docs/hardware/OAM.md` table mention.

- **`BG_LOAD` / `GFX_LOAD` statement macros from `<snes/asset.h>`
  (audit H3)** — parallel API to the typed `bgLoad` / `gfxLoad`
  functions. Both did the same thing; the macros are gone, the
  typed form is the only form.

- **`lib/source/opensnes_font_2bpp.h` (chantier P3.2)** — orphan
  font header with 1536 bytes of inlined data and unused `FONT_*`
  macros, referenced by nothing. Drops 219 lines of dead code.

- **`examples/maps/dynamic_map` C64 sprite converter dead code** —
  `convertC64Sprite()`, `getPixel()`, `isBitSet()`,
  `sprite_temp[256]`, the `c64_sprite` extern, and the 144-byte
  data block. Unused since the example was ported. Drops 161 LOC.

### Fixed

- **QBE w65816 emit pads DL/DW init data (chantier C.5)** —
  `compiler/qbe/emit.c` `emit_init_data()` now adds `.dsb N, 0`
  after each emitted directive whose written size is smaller than
  `dtype_size[type]`. Without this, `static const Struct { ptr }`
  values had every field after the first pointer at the wrong ROM
  offset (cproc lays out 8-byte stride for `u8 *`, but WLA-DX
  writes 3 bytes for `.dl <symbol>`). The bug had never manifested
  in shipping code because no example carried such a struct; the
  fix unblocks the typed `BgAsset` value shipped in D.2.

- **`scenePush` from `update` no longer overruns the VBlank
  budget (audit H2)** — the pushed scene's init used to share the
  caller's already-consumed window; if init did heavy DMAs it
  could exceed the budget and the PPU would silently drop the
  writes. See "Changed" above for the dispatcher refactor.

### Compiler

- **JSL-in-conditional codegen bug confirmed silently fixed
  (chantier C.7)** — the `MODE_LARGE_SIZE` / `MODE_SMALL_SIZE`
  workaround macros (which existed solely to keep helper calls
  from inlining as JSLs inside an `if (sz == 0) { sz = helper(); }
  if (sz == 8) ...` chain) are converted back to plain functions
  in their own translation unit (`lib/source/sprite_dynamic_helpers.c`).
  `slopemario` (the historical repro) and four other examples
  that link the dynamic sprite engine still render correctly with
  real `jsl` calls in the codepath. Memory note
  `cc65816_conditional_jsl_codegen_bug.md` updated to mark FIXED.

- **`compiler/PINS.md` qbe SHA bumped** to pull in the C.5 fix.

### Documentation

- **Framework trilogy headers cross-reference each other** —
  `<snes/scene.h>` carries an explicit "`Scene` ≡ `GameLoopConfig`"
  paragraph, `<snes/gameloop.h>`'s "When NOT to use this" points
  at `<snes/scene.h>` for state-machine needs, and `asset.h` drops
  the "two flavours" section in favour of "typed value is the
  contract".

- **Stale doc references purged**: `gameloop.h`'s "future C.3 may
  close [the indirect-call TCO] gap" speculative promise dropped,
  the "scene_2d / scene-stack module that's planned next" forward
  reference updated to point at the now-shipped scene module,
  `asset.h`'s "may be added once the patterns settle" sprite-asset
  hint replaced with "out of scope here".

- **`scene.h` documents the contract edge cases** — null `update`
  is documented as undefined (no runtime check by design), the
  `scenePop`-from-`init` pattern pops the scene before its first
  update, push-cascade from `init` runs all chained inits in the
  same VBlank window, scene-swap idiom is `scenePop(); scenePush(next);`,
  inter-scene argument passing uses globals (out of scope by
  design).

- **`docs/mainpage.md` API Reference** lists the three framework
  headers under a new "Framework opt-ins" subsection.

- **README.md and `examples/README.md` example counts refreshed**
  from 53 / 36 to the actual 54.

- **`KNOWN_LIMITATIONS.md` refreshed** — two entries promoted
  🟠 → 🟢 (WLA-DX `.ACCU`/`.INDEX` tracking, now lint-enforced;
  SuperFX/snes9x detection, now covered by the Mesen2-headless
  CI phase). Two stale entries removed (TCO and A-cache through
  `pha` — both fixed in earlier chantiers but still listed as
  open). The "five [KNOWN_BUG] entries" intro line corrected to
  "one" — the only remaining compiler known-bug is the cosmetic
  `leaf_opt=1` comment marker on non-leaf frameless functions.

### Internal cleanup

- **`MODE_LARGE_SIZE` / `MODE_SMALL_SIZE` extracted to a shared
  internal header (chantier P3.2)** — were duplicated identically
  in `sprite_dynamic_dispatch.c` and `sprite_dynamic_meta.c`. Now
  live in `lib/source/sprite_dynamic_internal.h` (and after C.7
  was confirmed fixed, the macros became plain functions in
  `sprite_dynamic_helpers.c`).

- **`sprite_dynamic_dispatch.c` "legacy" comments → "internal"
  (chantier P3.2)** — the ASM entry points behind `oamDynamicInit`
  / `oamDynamicDraw` are not deprecated, they are the
  implementation layer.

### Process / build

- **`.gitignore`: track `lib/source/**/*.h`** — required because
  internal-only headers (`sprite_dynamic_internal.h`) live next to
  their `.c` files, but the previous rule treated all `.h` outside
  `lib/include/` as build artefacts.

## [0.15.2] - 2026-05-01

First of the three "framework opt-ins" promised by `PHILOSOPHY.md`
(alongside the planned scene/state stack and the asset bundle
convention). Ships an opt-in `gameloop` module that owns the
`while (1) WaitForVBlank(); update();` cadence so user code can stay
focused on its own logic.

### Added

- **`<snes/gameloop.h>` + `gameloop` library module (chantier D.1)** —
  opt-in via `LIB_MODULES`, not auto-included by `<snes.h>`. Public
  surface is one struct and one function:
  ```c
  typedef struct {
      void (*init)(void);     // optional, NULL to skip
      void (*update)(void);   // required, MUST NOT be NULL
  } GameLoopConfig;

  void gameLoopRun(const GameLoopConfig *cfg);  // never returns
  ```
  Implementation is three lines of actual logic. The framework owns
  the WaitForVBlank → update cadence and nothing else: no
  `consoleInit()`, no `setMode()`, no screen on/off — all of that
  remains caller-driven so an existing example can opt in by
  extracting init and update into static functions and having
  `main()` hand off to `gameLoopRun`. Documented in the header,
  including the explicit "When NOT to use this" section listing
  state-machine and custom-rhythm patterns that don't fit.

### Changed

- **`examples/basics/timer`, `examples/basics/random`,
  `examples/input/controller`** migrated to the gameloop framework
  as canonical demos of the common pattern (single VBlank sync, an
  `update` that reads input and writes to the tilemap, no custom
  rhythm). ROM bytes change (one indirect call per frame for the
  update dispatch); visual regression at frame 120 is identical for
  controller and timer, shifts ~62 pixels for random's DEC line —
  a one-pixel-column timing offset from the indirect-call overhead
  that's visually indistinguishable. basics/random's baseline was
  refreshed to absorb the shift.

- **`examples/games/breakout` and `examples/games/tetris` deliberately
  NOT migrated.** Both have custom synchronisation rhythms — breakout
  ends each frame with `WaitForVBlank(); oamUpdate();` (work-then-
  sync, with the OAM DMA piggybacking on the same VBlank), tetris
  drives WaitForVBlank from inside per-state functions. The framework
  imposes sync-then-work; migrating either would either drop them to
  30 fps or require restructuring that obscures more than it teaches.
  The "When NOT to use this" section in `gameloop.h` is calibrated
  against exactly these patterns.

### Documentation

- **PHILOSOPHY.md → `gameloop`** — first of the three opt-in framework
  pieces is no longer a placeholder.

## [0.15.1] - 2026-05-01

Audit closure pass. No SDK-consumer-visible changes; the work
finishes off two items from the original 2026-04-26 remediation
plan that the v0.15.0 cycle left partial.

### Added

- **`devtools/lint_asm.py`** — enforces the explicit `.ACCU` /
  `.INDEX` marker policy after every `rep`/`sep` in hand-written
  `.asm` files (lib/source/, templates/). The bug this prevents
  is silent: WLA-DX's per-object-file mode tracking loses
  precision at branch merges and at section boundaries; the
  assembler has historically shipped 2-byte `cpx #0` (8-bit
  immediate) where 3 bytes were needed, cascading misalignment
  through every following instruction. Explicit markers override
  the inferred state — they are pure directives so adding them
  is byte-for-byte identical to the prior ROM. Wired into the
  `Lint` GitHub workflow as the `asm-markers` job.
- **`tools/sa1-patch/`** — dedicated C tool that flips bits 0-1
  of byte $7FD5 in a freshly-linked .sfc to mark it as SA-1
  rather than LoROM. Replaces a python3 one-liner that used to
  live inline in `make/common.mk`, fitting the same source-tree
  pattern as `gfx4snes`, `font2snes`, `smconv`, etc. (audit P2.4
  #3).

### Fixed

- **`devtools/lint_commits.py`** — skip GitHub-style merge commit
  subjects (`Merge pull request #N from owner/branch`,
  `Merge branch 'X' into Y`, `Merge remote-tracking branch ...`).
  Previously every release-PR merge into `main` failed the Lint
  workflow because the auto-generated wrapper subject doesn't
  satisfy Conventional Commits; happened on PR #35 and PR #36
  during the v0.15.0 release flow. The contributor's own commits
  in the same range are still linted individually, and the
  merge commit's body still gets the `Co-Authored-By:` rejection
  check. `.claude/rules/commits.md` updated alongside.

### Build

- **490 `.ACCU` / `.INDEX` markers added** across 21
  hand-written `.asm` files (lib/source/ + templates/),
  generated by `devtools/lint_asm.py --fix`. Top contributors:
  `templates/crt0.asm` (58), `lib/source/sprite_dynamic.asm`
  (69), `lib/source/audio.asm` (55), `lib/source/map.asm` (47),
  `lib/source/snesmod.asm` (46). Verified byte-identical against
  the v0.15.0 ROMs via SHA-256 over all 53 examples.

### Documentation

- **`.claude/rules/testing.md`** gains an "Impacted-Examples
  Triage" section that codifies the workflow used during the
  chantier C TCO validation: identify candidate examples →
  triage to a representative subset → present a small table
  with one "what to look for" per kept entry. Replaces the
  previous "list ALL impacted examples" instruction, which
  produced unreadable walls for Class A changes.
- **`.claude/rules/commits.md`** — new section documenting the
  merge-commit exemption for the lint policy.

## [0.15.0] - 2026-04-30

Audit-driven maintenance cycle (see `~/opensnes_audit_2026-04-26.md` and
`~/opensnes_remediation_plan_2026-04-26.md`). 19 of 23 plan items completed
across P0-P4. The SDK is now end-to-end CI-enforced: build green no longer
just means "it compiles" — it means visual regression, lag detection, runtime,
compiler patterns, bank $00 layout and submodule pins all hold. Adds the
`PHILOSOPHY.md` design-principles document, completes chantiers B (sprite)
and T (text) of P3.2 (public API surface 28 → 18 functions for sprite,
18 → 15 for text), lands the Mesen2-headless visual phase (P3.4) for real
GSU/SA-1 emulation coverage on CI, and ships the chantier C trilogy
(C.1 + C.2.1 + C.2.2) of tail-call optimisations in qbe/w65816 — 18 TCO
sites across the SDK, 4 of the 5 documented known compiler bugs cleared.

### Added

- **`PHILOSOPHY.md`** — design-principles document making the project's
  positioning explicit. OpenSNES is a 2D game engine for C developers
  who don't want to learn 65816 assembly to ship a SNES game; PVSnesLib
  is a thin C wrapper for hardware enthusiasts. The two sit at
  different altitudes of the same stack. Five principles guide every
  API decision (sane defaults with escape hatches, hidden quirks with
  documented escape, opt-in modules, type-safe boundaries, predictable
  performance). Linked from `README.md`, `CLAUDE.md`, `ROADMAP.md`.
- **`KNOWN_LIMITATIONS.md`** — public catalog of silent failures with
  severity tags (🔴 silent corruption / 🟠 silent build / 🟡 toolchain quirk /
  🟢 mitigated). 14 entries covering VBlank, DMA budget, WRAM port, bank $00,
  push order, `volatile` + QBE, `.ACCU` tracking, SA-1 SIWP, SuperFX/Mesen2,
  compiler optimisation gaps, type sizes, sprite-palette CGRAM offset.
- **`compiler/ABI.md`** — empirically verified calling-convention reference:
  LEFT-TO-RIGHT push, frame layout, return values, direct-page layout
  (`tcc__r*`), type sizes, calling C↔ASM templates, port-from-PVSnesLib
  checklist.
- **`compiler/PINS.md`** — pinned SHAs for `compiler/{cproc,qbe,wla-dx}` with
  a per-submodule list of carried-forward local patches.
- **`tools/opensnes-emu/test/BASELINES.md`** — visual-regression baseline
  schema and regen protocol.
- **`lib/contrib/` directory** — non-core engine modules. Currently houses
  `object.asm` (3 124 LOC game-entity engine) relocated from `lib/source/`
  so `lib/source/` only contains hardware-wrapping code.
- **Section "Who is OpenSNES for?"** in README — explicit prerequisites
  (65816 ASM, NMI/VBlank model, hex addresses) and non-targets, plus an
  enhancement-chip maturity table.
- **Branching policy** in `CONTRIBUTING.md` — invariants for `main` vs
  `develop`.
- **2 compiler regression guards** — `test_arg_push_order` (LEFT-TO-RIGHT
  ABI) and `test_section_directives` (`.ACCU 16` / `.INDEX 16` markers).
  Compiler test suite: 60 → 62.

### Changed

- **`tools/opensnes-emu/` is now a public submodule** at
  `github.com/k0b3n4irb/opensnes-emu` (was a local-only directory in the
  user's tree). History was rewritten with `git filter-repo` to strip 275
  generated build artifacts (.sfc, .sym, .o, .obj, etc.) — repo size went
  from 218 MB to 11 MB tracked source.
- **CI runs the full ~390-check test suite** (was build-only). Drop of
  `--quick` adds the 60-test compiler-pattern phase. Added
  `--allow-known-bugs` so the 5 documented compiler-optimisation gaps
  (TCO + A-cache-through-pha + stale `leaf_opt` marker) report as
  `[KNOWN_BUG]` rather than failing the build.
- **`ROADMAP.md` resync** — corrects 52 → 53 examples, 212 → ~390 checks,
  60 → 62 compiler tests, 7 → 8 phases. Drops removed modules
  (animation, entity). Adds the contrib status for `object`. Pivots to
  the "post-v0.13.0 toward v0.14.0" snapshot.
- **`.claude/` is now tracked** (was entirely gitignored except one file).
  Hooks, rules, skills and shared settings ship with the repo so any
  Claude Code user gets the same gates. Personal `settings.local.json`
  remains gitignored.
- **`setMainScreen()` instead of `REG_TM = ...`** in 22 examples (style
  consistency; identical bytes generated). `short` → `s16` in three more.
- **Sprite API simplification (P3.2 chantier B)** — public sprite surface
  collapses from 28 to 18 functions:
  - `oamSet`/`oamSetEx`/`oamInit*` consolidations (B.A);
  - `oamDynamicDraw(id)` size-aware dispatcher replaces
    `oamDynamic{8,16,32}Draw` (B.1+B.2);
  - `OamDynamicConfig` struct + `oamDynamicInit(&cfg)` replace the
    5-arg positional `oamInitDynamicSprite` (B.3);
  - migrated 9 call sites across 5 example games + reverted a
    Y-1 over-compensation in the dynamic engine that was lifting
    Mario 1–2 px off the ground on flat terrain (B.4);
  - the NMI handler auto-flushes the dynamic engine via a new
    `dynamic_flush_hook` indirect call — main loops drop the
    explicit `oamInitDynamicSpriteEndFrame` / `oamVramQueueUpdate`
    pair (B.5);
  - legacy `oamInitDynamicSprite` and `oamDynamic{8,16,32}Draw`
    retire from the public header; their ASM symbols stay as the
    internal mechanism (B.6 modest);
  - `oamMetaDrawDyn(id, x, y, meta, gfx, OBJ_SMALL/OBJ_LARGE)`
    replaces `oamMetaDrawDyn{8,16,32}` — engine resolves pixel size
    from the size pair set at init (B.6 aggressive part 1);
  - simple init flushes (likemario, slopemario, dynamic_sprite)
    migrate to a single `WaitForVBlank()` that fires the auto-flush
    hook under force blank (B.6 aggressive part 2 partial);
  - `oamDynamicDrainQueue()` lets the multi-VBlank init-time drain
    happen via the same NMI auto-flush, with a draining flag that
    inhibits the end-frame hide step during the drain — which lets
    the legacy `oamInitDynamicSpriteEndFrame` / `oamVramQueueUpdate`
    retire from the public header for good (B.6 aggressive part 2
    complete).
- **Text API simplification (P3.2 chantier T)** — public text surface
  collapses from 18 to 15 functions:
  - `textPrintS16`, `textDrawBox` retired; internal `textFillRect`
    made `static` (T.1) — none had callers across the 53 examples
    or the library;
  - text writers (`textPutChar`, `textClear`, `textFillRect`)
    auto-flush via the NMI tilemap_update_flag (T.4) — 17 examples
    drop the manual `textFlush()` call. `textFlush()` stays public
    as the explicit primitive for hand-rolled tilemap writers.
- **`textGetX()` / `textGetY()` restored** — initially dropped in
  T.2 on a "zero callers" sweep, then reintroduced after the unit
  test fixture in opensnes-emu surfaced as a legitimate caller
  reading cursor advancement. Two 1-line accessors are the right
  shape for testable internal state.
- **NMI handler gains a `dynamic_flush_hook` 24-bit function pointer**
  in the bank-$00 register area. Defaults to a single-`rtl` no-op
  stub; `oamInitDynamicSprite` repoints it at `oamDynamicNmiFlush`
  which calls `oamInitDynamicSpriteEndFrame` + `oamVramQueueUpdate`
  every VBlank. Cost for ROMs that don't use the dynamic engine: one
  PEA + JML indirect + RTL ≈ 25 cycles per frame.
- **Mesen2-headless visual regression phase (P3.4)** — second visual
  phase that runs the four chip-using ROMs (SuperFX 3D, SuperFX
  Hello, SA-1 Hello, SA-1 Starfield) through Mesen2 in `--testrunner`
  mode for real GSU/SA-1 emulation. snes9x's libretro core in
  opensnes-emu does not detect the GSU chip in our ROM headers, so
  its visual phase only validates "boots without crashing" for those
  ROMs; Mesen2 fills the gap. Vendored `vendor/Mesen` binary +
  `scripts/install-mesen2.sh` for fresh contributor setup.
- **TCO for trivial wrappers (chantier C.1)** — qbe/w65816 backend
  now emits `jml callee` instead of the full `jsl + frame teardown
  + rtl` for non-leaf functions whose every Ocall is in tail
  position (e.g. `unsigned short call_add(a, b) { return add_u16(a, b); }`).
  The TCO emission path was already in place; the remaining gate
  was the conservative "non-leaf needs a frame" rule, relaxed to
  recognise that a function with only tail Ocalls never executes
  past a call and so cannot have temps that need across-call
  storage. Result: 3 of the 5 known compiler-bug tests cleared
  (plx_cleanup wrapper variants, acache_pha through pha, lazy_rep20
  for pure tail calls); −5 cycles + −2 ROM bytes per tail call site.
  Includes an env-gated diagnostic (`CC_TRACE_TCO=1`) that logs each
  TCO eligibility decision — zero-cost when the env var is unset.
- **TCO for framed void-tail-call wrappers (chantier C.2.1)** —
  extends C.1 to functions that have a real frame because of an
  earlier non-tail call, but whose final tail call takes zero
  arguments. The Ocall handler now emits a `tsa; clc; adc.w
  #framesize; tas` teardown immediately before the `jml` (gated on
  `framesize > 2` to mirror the prologue's elision of phantom
  alignment-only frames). 10 new TCO sites unlocked across the SDK,
  including `oamDynamicDrainQueue`, `textInit`, `run_frame` (breakout
  main loop), `stateGameOver`/`stateTitle` (tetris), `changeObjSize`
  (object_size example) and `koopatroopaupdate` (likemario AI).
- **TCO for chained tail calls (chantier C.2.2)** — closes the
  `return f(g(x))` pattern, where the inner call is a regular jsl
  (its result feeds the outer arg) and the outer is a tail call.
  The Oarg handler stores each outgoing arg to its caller-slot
  position (offset `4 + framesize + ...` while the frame is still
  up); the existing Ocall teardown then lifts SP back to the
  function-entry point so the callee sees the args at canonical
  `4`, `6`, ... offsets. Required two supporting changes:
  count_fn_param_bytes() now falls through to a slot-walking helper
  for non-leaf functions where Opar* has been lowered to slot
  reads, and an alloc-safety guard declines C.2.2 on functions
  containing any local Oalloc* (the frame teardown would invalidate
  any pointer-to-local that escaped via the tail call — caught
  the hard way: textPrintU16's `char buf[6]` + `textPrint(p)`
  pattern produced a 101-pixel diff in basics/random's DEC line
  before the guard landed). Cleared the last TCO known-bug
  (`tail_call`'s call_chain check) and unlocked 3 more sites in
  the lib (mouseGetX/Y, colorMathTransparency50). Test suite
  without `--allow-known-bugs`: 397/399 → 398/399; the only
  remaining known-bug is nonleaf_frameless's stale ASM-comment
  marker, orthogonal to TCO.

### Fixed

- **SNES PPU sprite Y +1 scanline quirk** — caller-passed Y was off
  by one row from the rendered top because OAM_Y=N renders on
  scanlines N+1..N+8. The `oamSet` ASM and `oamSetY` C path applied
  the `-1` compensation in 87a0ae2; the macros `oamSetFast` /
  `oamSetXYFast` were missed and silently rendered one scanline
  lower than the equivalent `oamSet` call. Now uniform across all
  five entry points so callers can mix the fast and slow APIs without
  drift. `oamHide` is exempt (writes 240 directly).
- **`lib/source/hdma.c:89`** — `sine_quarter[63] = 256` truncated to 0 in
  `u8`, leaving a 1-pixel notch at sin(90°) on every HDMA sine effect.
  Cap the table at 255.
- **`examples/games/tetris/render.c:346`** — `u8 tile` couldn't hold
  `TILE_BORDER_H | PAL1 = 0x409`, dropping the palette bits silently and
  rendering the line-clear flash with the wrong palette. Promote to `u16`.
- **`examples/memory/sa1_starfield/`** — `USE_FASTROM := 1` eliminates
  the 50 % VBlank lag (150/300 frames → 0/300). The 128-bird OAM-update
  loop was running into the next NMI on SlowROM.
- **Hooks `pre-commit-check.sh` / `mark-tests-passed.sh`** — outputted
  `{"decision": "allow"}` (invalid for the Claude Code schema) and
  pointed contributors to non-existent test scripts. Now run silently
  on the pass path and reference the real
  `node test/run-all-tests.mjs --quick` runner.
- **`.gitignore` cleanup** — `.claude/` entry was a blanket gitignore that
  hid project-wide policies. Replaced with the precise
  `.claude/settings.local.json` exclusion.
- **3 hardcoded `<home>/...` paths** in `.claude/rules/` and
  skills replaced with `$PVSNESLIB_HOME`.
- **Two dead unit fixtures** (`unit/animation`, `unit/entity`) referenced
  modules removed from `lib/`. Build phase passed from 76/78 to 76/76.
- **2 stale visual baselines** (`graphics/sprites/dynamic_metasprite`,
  `maps/slopemario`) regenerated after recent ASM/c-bit fixes; baseline
  for `memory/sa1_starfield` captured for the first time after the
  FastROM bump.
- **12 latent C warnings** surfaced by the new clang lint pipeline —
  unused locals, dead helper functions (`writestring_bg2`, `refresh`),
  unused parameters in callback ABI signatures.

### Build

- **Bank $00 ROM overflow check** runs on every link
  (`devtools/symmap/symmap.py --check-bank0-overflow` invoked from
  `make/common.mk`). String-literal spills now fail the build instead of
  producing garbage at runtime. `SKIP_BANK0_CHECK=1` escapes if needed.
- **`make verify-toolchain`** compares each compiler-submodule HEAD
  against `compiler/PINS.md`. CI calls it before every build — drift
  fails fast with a fix-it message naming the right remediation.
- **clang `-fsyntax-only -Wall -Wextra -Werror`** runs in parallel with
  cc65816 in the `%.c.o` rule (cproc ignores `-W*`). The SDK is
  warning-clean and stays that way. `SKIP_LINT=1` for environments
  without clang.
- **Sed QBE→WLA-DX transform removed.** Empirical audit showed 9 of 10
  patterns matched nothing in current QBE output (QBE emits `.db`/`.dw`/
  `.dl` natively). The 10th pattern only deleted `/* end */` comments
  that WLA-DX accepts. `lib/Makefile` lost 12 lines of fragile sed.
- **Memmap dependency tracking** — `wrap_asm` consumers now list
  `$(MEMMAP_INC)` as a real prerequisite. `touch templates/memmap.inc`
  triggers a rebuild instead of producing stale objects.
- **FastROM Makefile flag** documented; SA-1 Starfield uses it.

### CI

- **Functional-tests job** — opensnes-emu test suite gates PR merges
  on Linux. Caches WASM core build by `bridge.cpp` hash; cache hit
  brings full-suite runtime to ~3 minutes.
- **Tag-on-main guard** — `release.yml` rejects a tag whose commit is
  not reachable from `origin/main`. Tags can only be cut from the
  release-PR merge.
- **Lint workflow** (`lint.yml`) — runs `lint_commits.py` on every PR
  and direct push to `main`/`develop`.
- **Lint workflow handles force-push** — after a force-push,
  `github.event.before` points to a now-dangling commit that
  `actions/checkout` does not fetch, so `git log ${BEFORE}..HEAD`
  used to fail with exit code 2 (indistinguishable from a real lint
  violation in the workflow output). Now `git rev-parse --verify`
  the SHA first and fall back to `origin/main..HEAD` if it does
  not resolve. The lint policy itself is unchanged.
- **Mesen2-headless phase wired up on CI** — runs on `ubuntu-22.04`
  (matches Mesen2's published x64-AOT build environment, avoids the
  libstdc++ ABI mismatch that surfaces on 24.04 as `std::bad_cast`
  in `MesenCore.so::InitDll`). Installs `xvfb` for a virtual display
  and `libsdl2-dev` for the runtime SDL2 the native core dlopens at
  startup. A 128 KB sanitised settings.json fixture in
  `tools/opensnes-emu/test/fixtures/mesen2-config/` is copied to
  `~/.config/Mesen2/` before launch — bypasses the first-run wizard
  and provides the per-system config subtrees `MesenCore.so`
  dynamic_cast<>s during init.
- **`visual-mesen2.mjs` auto-wraps Mesen2 in `xvfb-run -a`** when
  `$DISPLAY` is unset, so the same phase runs on a developer's
  desktop and on a headless CI runner without conditional logic.
  Failure messages now include the trailing 2 KB of Mesen2 stdout
  / stderr, surfacing the actual failure signature (DllNotFound,
  std::bad_cast, etc.) inline in the CI log instead of as an opaque
  exit code.

### Testing

- **Visual-regression baselines** carry provenance metadata
  (`rom_sha256`, `snes9x_commit`, `captured_at`). The runner emits
  `[WARN]` on drift instead of silently producing a misleading diff.
- All 53 baselines re-captured against the current `make`-built ROMs.
- **Compiler test runner** marks 5 unimplemented optimisations as
  `knownBug()` instead of `fail()` — TCO (3 tests), A-cache through
  pha (1), and the stale `leaf_opt=1` marker for non-leaf functions
  (1). Without `--allow-known-bugs` they still fail; with the flag
  they report `[KNOWN_BUG]` so a contributor implementing one sees
  green immediately.
- **Mesen2 visual baselines** added for the four chip-using ROMs
  (`graphics/effects/superfx_3d`, `memory/superfx_hello`,
  `memory/sa1_hello`, `memory/sa1_starfield`) under
  `tools/opensnes-emu/test/baselines/*.mesen2.bin`. Per-ROM diff
  overrides for the two animated ones (cube rotation 2000 px,
  starfield scroll 1500 px) absorb 1-frame timing drift between
  machines without losing the "chip ran vs chip-NOT-DETECTED black
  screen" signal that is the actual point of the phase.
- **Unit fixture sync after sprite Y quirk** — 13 Y assertions in
  the opensnes-emu `unit/sprite` fixture updated to expect the
  `(input - 1)` convention now applied uniformly across the OAM
  setters. Header note documents the convention so future test
  authors see it. Phase result: `73/73 passed` (was 14 fail / 59
  pass before the sync).

### Tooling

- **`devtools/verify_toolchain.py`** — parses `compiler/PINS.md` and
  enforces submodule-pin invariants.
- **`devtools/lint_commits.py`** — Conventional-Commits subject
  validation + `Co-Authored-By:` rejection.

### Documentation

- **`compiler/ABI.md`**, **`KNOWN_LIMITATIONS.md`**,
  **`tools/opensnes-emu/test/BASELINES.md`**, **`lib/contrib/README.md`**
  added as canonical references.
- **`README.md`** gains the audience-explicit section, chip maturity
  table, and a prominent link to `KNOWN_LIMITATIONS.md`.
- **`ROADMAP.md`** resynchronised against current state.
- **`CONTRIBUTING.md`** documents the branching policy.
- **`.claude/rules/release.md`** has the full release flow with ASCII
  diagram and `make verify-toolchain` in the pre-release checklist.
- **5 stale "212 checks" / "52 examples"** references corrected across
  `.claude/rules/*.md` and the README.

## [0.13.0] - 2026-03-26

### SuperFX Phase 3-4 — Mandelbrot + Wireframe Cube

- **FMULT validated**: 4.12 fixed-point multiply confirmed (2.0×2.0=4.0, 1.5×3.0=4.5).
  Formula: `result_4_12 = FMULT_output << 4` (4× ADD R0).
- **Mandelbrot fractal**: 256×128 computed by GSU via FMULT+PLOT, 16-color palette,
  4.12 fixed-point iteration (z=z²+c, 15 max iterations). LOOP instruction for
  Y iteration (body exceeds BNE 8-bit range). CACHE for ~3× speedup.
- **Wireframe cube**: 12-edge Bresenham line drawing via PLOT, Y+X axis rotation
  computed in C (sin/cos table), orthographic projection. Chunked 4×4KB VBlank DMA
  (no flicker, ~15 FPS). Function splitting to avoid framesize>255.
- **WRAM stub overflow fix**: stub grew to 90 bytes with parameterized SCBR/R8,
  gsu_wram_area increased from 64 to 96 bytes.
- **Mesen2 backward branch bug**: confirmed via bsnes comparison. BNE/BRA+STW
  works on bsnes (cycle-accurate) but corrupts on Mesen2. bsnes is the reference
  emulator for SuperFX testing.

### Documentation

- **READMEs + screenshots**: all 4 SuperFX examples fully documented with
  emulator compatibility table (bsnes/Mesen2/snes9x).
- **EXAMPLES_BY_CATEGORY.md**: added Enhancement Chips section (SA-1 + SuperFX).
- **LEARNING_PATH.md**: added Level 6 (Enhancement Chips).
- **REGISTERS.md**: added SA-1 ($2200-$230E) and GSU ($3000-$303F) register tables.
- **MEMORY_MAP.md**: added SA-1 I-RAM/BW-RAM and SuperFX SRAM/cache layouts.

### Examples (56 total, +4 new SuperFX)

- **superfx_hello**: boot diagnostic + SRAM byte/word + FMULT 4.12 validation
- **superfx_bitmap**: 16-color gradient via PLOT hardware
- **superfx_mandelbrot**: fractal set via FMULT + PLOT (4.12 fixed-point)
- **superfx_3d**: rotating wireframe cube (Bresenham + PLOT, 2-axis rotation)

## [0.12.0] - 2026-03-23

### SuperFX (GSU) Enhancement Chip Support (NEW)

- **SuperFX coprocessor**: full build system support (`USE_SUPERFX=1`).
  Two-stage GSU assembly pipeline: `.sfx` -> `wla-superfx` -> `.sfx.bin` -> `.incbin`.
- **PLOT bitmap rendering**: GSU renders 16-color gradient via hardware PLOT
  instruction at 21.47 MHz with CACHE optimization. Column-major tile layout,
  pixel cache flush via RPIX.
- **Three critical GSU rules discovered**:
  1. Branch delay slot -- NOP after every BNE/BRA (instruction always executes)
  2. STOP pre-fetch -- NOP padding before STOP (pipeline halts prematurely)
  3. RPIX pixel cache flush -- last 8 pixels per row stay in internal cache
- **superfx_hello**: boot diagnostic with STB/STW SRAM write tests
- **superfx_bitmap**: 16-color rainbow gradient rendered by GSU PLOT hardware
- **superfx.h**: complete GSU register definitions ($3000-$303F)
- **WRAM execution**: mandatory for all GSU launches (ROM bus exclusive)
- **21.47 MHz + CACHE**: ~6x speedup over uncached 10.74 MHz baseline

### SA-1 Enhancement Chip

- **SA-1 murmuration demo**: 128 dots in Lissajous sine patterns at 10.74 MHz.
  Uses `lda.l sine_table,x` (opcode $BF) for DB-independent ROM reads.
  4 brightness palettes for depth illusion on dark blue background.

### Build System

- **Unified memmap files**: deleted 3 duplicate `lib/source/lib_memmap*.inc`,
  single source of truth in `templates/memmap*.inc`.
- **runtime.asm moved to lib/**: compiled once per config instead of per-example.
- **Per-example SA-1/SuperFX boot**: `project_sa1_boot.asm` generated from
  local override or template default.

### Documentation

- **SuperFX tutorial**: `docs/tutorials/superfx.md` covering architecture,
  PLOT rendering, assembly rules, WRAM execution, emulator compatibility.
- **SA-1 tutorial**: `docs/tutorials/sa1.md` with I-RAM patterns and debugging.
- **GETTING_STARTED.md rewritten**: Game Developer vs SDK Developer paths.
- **All examples documented**: 54 READMEs + screenshots (opensnes-emu).
- **Documentation audit**: fixed broken links, updated example count, added
  tutorials index.

## [0.11.0] - 2026-03-21

### SA-1 Enhancement Chip Support (NEW)

- **SA-1 coprocessor**: full build system support for SA-1 cartridges
  (`USE_SA1 := 1`). Includes ROM header (cart type $35), memory maps,
  post-link $FFD5 patching, and per-example boot stub override.
- **SA-1 boot infrastructure**: crt0.asm initializes SA-1 (reset vector,
  I-RAM write protection SIWP=$FF, release from reset, magic byte handshake).
- **Per-example SA-1 boot**: each SA-1 example provides its own `sa1_boot.asm`.
  crt0.asm includes `project_sa1_boot.asm` (local override or template default).
- **sa1.h / sa1.c**: register definitions ($2200-$230E), `sa1Init()` function.
- **Key discovery**: SIWP/CIWP bit=1 means WRITABLE (not protected despite
  the register name). Documented in `.claude/SA-1.md`.

### Build System

- **Unified memmap files**: deleted 3 duplicate `lib/source/lib_memmap*.inc`,
  all 18 library ASM files now reference `templates/memmap*.inc` via
  `-I ../templates`. Single source of truth for memory maps.
- **runtime.asm moved to lib/**: compiled once per config (lorom/hirom/sa1)
  instead of 46 times per example. `RUNTIME_OBJ` always linked from library.

### Compiler

- **WLA-DX .ACCU/.INDEX override warning**: detects when `rep`/`sep` tracking
  diverges from explicit `.ACCU`/`.INDEX` directives after branch merges.
  Flags reset at `.ENDS` boundaries to avoid false positives.
- **Leaf optimization fix**: `leaf_opt = fn->leaf && !fn->dynalloc` (was
  `!fn->dynalloc`). Prevents non-leaf functions from corrupting JSL return
  addresses with SSA temporaries.

### Runtime

- **Dynamic sprite state moved to bank $00**: RAMSECTION relocated from
  bank $7E slot 2 to bank 0 slot 1 — C code can now access variables
  via `lda.l $xxxx` (WRAM mirror, below $2000).

### Examples (52 total, +3 new)

- **sa1_hello**: SA-1 boot diagnostic — displays coprocessor status codes.
- **sa1_speed**: SA-1 32-bit counter at 10.74 MHz — shows 69K increments/frame.
- **sa1_starfield**: 128-dot murmuration with Lissajous sine patterns.
  4 sine lookups per bird using `lda.l sine_table,x` (DB-independent ROM reads),
  4 brightness palettes for depth illusion on dark blue background.

### Documentation

- **SA-1 tutorial**: `docs/tutorials/sa1.md` — architecture, setup, I-RAM
  communication patterns, assembly tips, Mesen2 debugging guide.
- **GETTING_STARTED.md rewritten**: two clear paths — "Game Developer" (download
  release, just needs `make`) vs "SDK Developer" (clone, build from source).
- **6 missing READMEs added**: all 52 examples now have README.md + screenshots
  (generated via opensnes-emu headless API).
- **Documentation audit**: fixed 4 broken links, updated example count 41→52,
  added SA-1 to all doc indexes, added tutorials table to docs/README.md.

## [0.10.0] - 2026-03-21

### Library

- **Dynamic metasprite engine**: `oamMetaDrawDyn32()`, `oamMetaDrawDyn16()`,
  `oamMetaDrawDyn8()` — multi-tile sprite characters with per-frame VRAM streaming.
  Iterates MetaspriteItem arrays and calls the proven oamDynamic*Draw functions
  per sub-sprite. oamMetaDrawDyn16 includes `sprsize` parameter for correct
  name table bit handling in SMALL mode.

### Build System

- **Eliminated `combined.asm`**: each ASM source (crt0, runtime, data_init_start,
  user ASMSRC) is now compiled as a separate object file. Fixes HiROM ROMBANKMAP
  linker errors and removes all `cat >>` file concatenation.
- **common.mk refactoring**: 529 → 303 lines (-43%), 32 → 15 conditionals (-53%).
  New `wrap_asm` macro factors the duplicated memmap-include-and-assemble pattern.
  `_HAS_SOUNDBANK` computed once replaces 6 nested conditional blocks. `$(if)`
  one-liners replace multi-line ifeq/else/endif blocks.
- **smconv patched**: generates FORCE sections with `.ORG 0` and `SOUNDBANK_BANK`
  in header directly — eliminates 3 sed post-processing calls.
- **Soundbank multi-bank support**: soundbanks >32KB correctly split across
  multiple ROM banks with FORCE placement. Tested with 56KB (LoROM, 2 banks)
  and 59KB (HiROM, 2 banks) soundbanks.
- **HiROM soundbank support**: soundbank assembled as separate object to avoid
  ROMBANKMAP conflicts. HiROM `.ORG $8000` override for bank mirror access.
- **HiROM text module fix**: `text.asm` and `text4bpp.asm` now include the correct
  HiROM memmap conditionally (was hardcoded to LoROM, blocking all HiROM+text builds).
- **HiROM ROMBANKS**: increased from 4 to 8 (512KB) to accommodate large soundbanks.
- **macOS compatibility**: `sed -i.bak` instead of `sed -i` for BSD sed portability.
- **Header template**: ROM_NAME via single sed, numeric values (CARTRIDGETYPE,
  ROMSIZE, SRAMSIZE) via `.DEFINE` in project_config.inc.
- **Fixed `make clean`**: removed stale `tests/` directory reference.

### Compiler

- **Zero warnings**: 72 Clang warnings fixed across cproc (67) and QBE (5).
  Strict prototypes, switch default cases, operator precedence parentheses,
  assignment-as-condition, sign comparison, unused variables.

### Tools

- **Zero warnings**: gfx4snes, smconv, img2snes, tmx2snes — strict prototypes,
  uninitialized variables, const qualifiers, missing newlines, duplicate
  instrument name handling in smconv (appends `_N` suffix).

### Examples (49 total, +3 new)

- **dynamic_metasprite**: port of PVSnesLib DynamicEngineMetaSprite — 3 OBJSEL
  configurations (8/16, 8/32, 16/32) selectable via D-PAD, glitch-free transitions.
- **snesmod_music_large**: "What Is Love" 108KB IT module — validates multi-bank
  LoROM soundbank (56KB across 2 banks).
- **snesmod_music_hirom**: "What Is Love" 210KB IT module — validates HiROM
  soundbank support with 64KB banks.
- **likemario**: renamed ACT_STAND/WALK/JUMP/FALL to MARIO_ACT_* to avoid
  conflict with map.h bitmask definitions.

## [0.8.0] - 2026-03-15

### opensnes-emu — Debug Emulator (NEW)

- **SNES debug emulator** powered by snes9x (WASM): load ROMs, run frames, capture
  screenshots, inspect VRAM/CGRAM/OAM/CPU/PPU state programmatically.
- **MCP server** with 14 tools for Claude Code integration (stdio transport).
- **Single source of truth**: `tests/` directory removed. All testing handled by
  `node tools/opensnes-emu/test/run-all-tests.mjs` — 212 checks across 7 phases.
- **Visual regression**: pixel-exact screenshot baselines for all 41 examples.
- **Lag frame detection**: measures steady-state lag over 300 frames per example.
- **Compiler benchmark**: cycle count comparison via `run-benchmark.mjs`.

### Compiler

- **fixMul/fixLerp**: rewritten in assembly using SNES hardware multiplier ($4202/$4203).
  C version overflowed because `(s32)a*(s32)b` compiled to 16-bit `__mul16`.
- **Alloc TSA**: alloc instruction now computes absolute stack address via `TSA+offset`,
  preventing aliasing with tcc compiler registers at $0000-$001F.
- **Benchmark baseline**: 33 functions, 1318 total cycles.

### Library

- **BG_4COLORS0 palette banking**: `bgInitTileSet` now computes CGRAM offset as
  `bgNumber*32 + paletteEntry*4` for Mode 0 (matches PVSnesLib).
- **HDMA channel 7 warning**: NMI handler uses DMA channel 7 for OAM — documented
  in hdma.h, window/transparent_window examples fixed to use channels 4+5.
- **fixMul/fixLerp/fixDiv**: hardware multiplier assembly (lib/source/math.asm).
- **objUpdateXY**: header corrected — parameter is raw index, not handle.
- **MultiPlayer5**: new mp5 module for multitap adapter support.

### Runtime

- **NMI handler**: MP5/mouse/scope extracted to SUPERFREE sections. Auto-joypad wait
  before all input reading. OAM DMA revert (preconfigured channel optimization caused
  Mesen2 regression — snes9x didn't catch it).

### Examples (41 total, +4 new)

- **Mode 0**: 4-layer 2bpp Kirby parallax demo (ported from PVSnesLib).
- **Mode 3**: 256-color 8bpp static display with split DMA loader.
- **Mode 5**: Hi-res 512×256 16-color display.
- **Tetris**: Korobeiniki music (SNESMOD), multi-line clear fix, RNG fix, gravity fix.
- **All 41 examples** now have README.md + screenshot.png.

### Documentation

- Streamlined root README (328→150 lines).
- Removed MATURITY_REVIEW.md (replaced by opensnes-emu real metrics).
- Updated all docs for 41 examples and opensnes-emu workflow.

### Removed

- `tests/` directory (17,701 lines) — fully migrated to opensnes-emu.
- `devtools/benchmark/` and `devtools/check_mvn/` — handled by opensnes-emu.
- `examples/benchmark/` — opensnes-emu handles benchmarking.

## [0.7.1] - 2026-03-10

### Build System

- **WLA-DX submodule updated** to latest upstream (42 commits) — assembler/linker
  improvements and bug fixes.
- **Fixed ASCIITABLE warnings**: moved `.ASCIITABLE` definition from `crt0.asm` into
  all memmap include files so every assembly unit gets the identity ASCII mapping.
- **Added `.ACCU 16` / `.INDEX 16`** to `runtime.asm` for correct WLA-DX register
  width tracking in math functions.
- **Release asset filenames now include version tag**
  (e.g. `opensnes_v0.7.1_linux_x86_64.zip`).

### Tooling

- **VS Code project configuration**: shared `settings.json` (file associations,
  IntelliSense), `tasks.json` (12 build/test tasks), `extensions.json`
  (WLA-DX syntax + C/C++ recommended).

### Dependencies

- **Updated vendored lodepng** from 20230410 to 20260119 in gfx4snes and img2snes.

### Housekeeping

- Added `.gitattributes` to fix GitHub language detection (all `.h` → C).
- Removed accidentally tracked `CLAUDE.md` files from repository.
- Updated `ATTRIBUTION.md` with complete dependency and contributor credits.

## [0.7.0] - 2026-03-10

### CI/CD

- **Pre-built binary releases**: new `release.yml` workflow triggered on version tags.
  Builds SDK on Linux, macOS, and Windows, runs tests, creates GitHub Release with
  platform zips attached automatically.
- Release zip filenames now include architecture (`opensnes_linux_x86_64.zip`,
  `opensnes_darwin_arm64.zip`, `opensnes_windows_x86_64.zip`).
- Build workflow skips tag pushes (handled by release workflow).

### Documentation

- **opensnes-emu debug emulator (single source of truth for testing)
  of OpenSNES vs PVSnesLib across 8 dimensions.
- **Published benchmark** (`docs/BENCHMARK.md`): 34-function comparison showing
  -30.3% total cycles vs PVSnesLib + 816-opt (32/34 function wins).
- Updated ROADMAP from v0.3.0 to v0.6.0 with structured v1.0 milestones.
- Updated README: beta status badge, comparison table, accurate counts (37 examples,
  28 headers, 60 compiler tests, 25 unit modules).
- Getting started guide now offers pre-built SDK download as primary option.

## [0.6.0] - 2026-03-09

### Compiler

- **Signed division and modulo**: emit `__sdiv16` / `__smod16` for signed `/` and `%`
  operators.
- **Fixed cproc `mktype()` uninitialized fields**: garbage in `type->qual` could cause
  mutable structs to be emitted as `.rodata` (ROM). Fixed by initializing all fields.
- Eliminated redundant loads in phi-move A-cache.

### Library

- **HDMA effect helpers**: new high-level library functions for wave, ripple, iris wipe,
  brightness gradient (`hdmaWaveEffect`, `hdmaBrightnessGradient`, etc.).
- Fixed `oamDrawMeta` return value and metasprite mode switching.
- Migrated color gradient HDMA to bank $00 RAM.
- Double-buffer ripple mode fix and edge wrapping.
- Iris tables moved to bank $00 for correct HDMA bank byte.

### Runtime

- Signed 16-bit division and modulo (`sdiv16` / `smod16`) in `runtime.asm`.
- Division-by-zero guard and X register preservation in software division.

### Examples

- HDMA helpers demo example.
- Migrated hdma_wave and hdma_gradient to library helpers.
- Fixed continuous_scroll: replaced fragile nmiSetBank callback with bgSetScroll.

### Build System

- Flattened `templates/common/` to `templates/`.
- Removed dead startup code from crt0.asm and libsnes.asm.

## [0.5.0] - 2026-03-08

### Compiler

- Fixed memory leaks in cproc (cleanup functions added).

## [0.4.0] - 2026-03-07

### Toolchain

- **smconv rewritten in pure C** (was C++). Simpler build, no C++ dependency.

### CI/CD

- cproc segfault retry for Windows MSYS2 stability.
- Replaced cproc|qbe pipe with temp file to catch cproc crashes.
- GitHub Pages deployment workflow for Doxygen docs.

### Documentation

- Restructured documentation with learning path and navigation hub.
- Removed Co-Authored-By requirement from commit messages.

### API

- **Removed 4 deprecated functions**: `padUpdate`, `dmaCopyToVRAM`, `dmaCopyToCGRAM`,
  `dmaCopyToOAM`. Use `padHeld`/`padPressed` and `dmaCopyVram`/`dmaCopyCGram`/`dmaCopyOam`.

## [0.3.0] - 2026-03-05

### Examples

- **Transparency rewrite**: Replaced placeholder color math demo with proper PVSnesLib-style
  transparency example — landscape (BG1, 4bpp) blended with scrolling clouds (BG3, 2bpp) via
  color addition, using assembly DMA loader for correct bank bytes.
- **HDMA gradient fix**: Improved step formula for smoother fade and deferred HDMA activation
  to button press.
- **Asset pipeline modernization**: All 36 examples now use `res/` subdirectories with gfx4snes
  Makefile rules for reproducible asset conversion from source PNGs. Removed tracked generated
  files (`.inc`, `_data.as`, `.pic`, `.pal`, `.map`) — these are now built at compile time.
- Converted all remaining BMP source assets to PNG.
- Added missing `.inc`/`_data.as`/`_meta.inc` entries to clean rules.

### Documentation

- Comprehensive README rewrite for all 36 examples with consistent formatting, hardware
  explanations, and build instructions.
- Added Mesen2 screenshots for key examples (breakout, likemario, collision_demo, etc.).

### Devtools

- Reorganized `devtools/` into one directory per tool, each with its own README.

### Housekeeping

- Removed unused project templates.
- Removed tracked gfx4snes-generated binary files from the repository.
- Fixed sprite32.pal size and removed unused assets.

## [0.2.0] - 2026-03-03

### Compiler

- **Fixed variable shift codegen** — `(1 << variable)` generated broken code because WLA-DX
  defaulted to 8-bit index registers per object file. Fixed by emitting `.ACCU 16` / `.INDEX 16`
  before each function.
- **Fixed variable shift stack offset** — `emitload_adj` now correctly adjusts +2 after `pha`
  in the shift loop.
- **-22% runtime cycles** vs PVSnesLib + 816-opt on benchmark suite (improved from -31% in v0.1.0)
- Added composite constant multiply (*20, *24, *40, *48, *96)
- Added inline multiply for *11 through *15
- Dead store elimination for inline multiply A-cache compatibility

### Library

- New modules: `map`, `object`, `debug`, `lzss`, `video`
- Mouse and Super Scope input drivers
- Assembly `oamSet()` — C version had framesize=158, causing visible slowdown with >2 sprites
- WAI-based `WaitForVBlank()` — saves CPU power
- Conditional BG scroll writes via `bg_scroll_dirty` bitmask in NMI handler
- NMI callback skip optimization (~260 cycles saved when using DefaultNmiCallback)
- `oamSetFast` macro for zero-overhead OAM writes
- Fixed `mode7Rotate` degree overflow
- Fixed SNESMOD FIFO clear
- Fixed `colorMathSetSource` CGWSEL bit 1 polarity
- Fixed write-only register reads in library code

### Examples

- 36 working examples (up from 25), 11 new:
  - **Games**: mapandobjects (object engine platformer), slopemario (slope collision)
  - **Maps**: dynamic_map (tilemap sprite engine)
  - **Graphics**: metasprite, object_size, mixed_scroll, mode1_bg3_priority, mode1_lz77, hdma_gradient
  - **Input**: mouse, superscope
  - **Basics**: collision_demo (AABB + tile collision)
- Removed variable-shift workarounds (collision_demo, background.c)
- Added GFX conversion rules to all example Makefiles (CI clean-build safe)

### Build System

- Multi-file C compilation support (`CSRC` variable)
- Automatic module dependency resolution in `common.mk`
- Bank $00 free space threshold warning in `symmap.py`

### Testing

- 57 compiler regression tests (up from 54)
- 25 unit test modules
- 36 example validations
- POSIX-compatible test scripts (macOS `grep -oE` instead of `grep -oP`)

## [0.1.0] - 2026-02-16

### Compiler (cc65816 — QBE w65816 backend)

- **-31.3% cycle count** vs PVSnesLib + 816-opt on benchmark suite
- 13 optimization phases: dead jump elimination, A-register cache, 8/16-bit mode tracking,
  leaf and non-leaf function optimization, comparison+branch fusion, dead store elimination,
  tail call optimization, and more
- Fixed unsigned integer promotion (u16 comparisons with values >= 32768)
- Fixed signed right shift (`>>` on negative values)
- Fixed function return values being clobbered by epilogue
- Fixed `__mul16` calling convention mismatch
- Added inline multiply for *3, *5, *6, *7, *9, *10
- String literals placed in ROM (saves WRAM)
- `pea.w` for constant arguments
- `.l` to `.w` address shortening for bank $00 symbols
- `stz` for zero stores to global symbols

### Library

- New modules: `mosaic`, `window`, `colormath`, `collision`, `entity`, `animation`, `sram`, `mode7`
- Modernized API with Doxygen documentation on all public headers
- `consoleInit()` sets sensible BG1 defaults (no extra setup needed for simple programs)
- Fixed CopyInitData 16-bit byte overrun (corrupted initialized static variables)
- HDMA support with direct and indirect tables

### Examples

- 25 working examples covering all subsystems:
  - **Games**: Breakout, LikeMario (platformer with scrolling)
  - **Graphics**: sprites (simple, dynamic, animated), backgrounds (Mode 1, Mode 7,
    Mode 7 perspective, continuous scroll), effects (fading, HDMA wave, gradient colors,
    transparency, window, mosaic)
  - **Audio**: SNESMOD music, sound effects
  - **Input**: two-player joypad
  - **Memory**: SRAM save/load, HiROM demo
  - **Text**: hello world, text formatting

### Build System

- Unified `make/common.mk` for all examples
- HiROM support (`USE_HIROM=1`)
- SRAM support (`USE_SRAM=1`)
- Library module selection (`LIB_MODULES=console sprite dma`)
- CI pipeline on Linux, macOS, and Windows (MSYS2)
- `make release` for SDK packaging

### Testing

- 54 compiler regression tests
- Example validation with memory overlap checking
- Multi-platform CI (Linux, macOS, Windows)

### Documentation

- Doxygen-documented public API
- Example READMEs with hardware explanations
- Progressive learning path from hello world to full games
