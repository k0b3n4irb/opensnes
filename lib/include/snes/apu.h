/**
 * @file apu.h
 * @brief Raw APU (SPC700) access — IPL upload and execution
 *
 * The S-SMP boots into a 64-byte IPL ROM speaking a handshake protocol
 * over the APU I/O ports ($2140-$2143). This module drives it from C:
 * wait for boot, push a wla-spc700-assembled binary into APU RAM, and
 * start it. It is the alternative to SNESMOD (snesmod.h) for projects
 * that want direct DSP control with a program of their own.
 *
 * Build side: list your APU program in the example Makefile's `SPCSRC`
 * (e.g. `SPCSRC := player.spc700.asm`); common.mk assembles it with
 * wla-spc700 against templates/memmap_spc700.inc into a flat
 * `player.spc700.bin` you `.incbin` and upload.
 *
 * @code
 * extern u8 spc_image[], spc_image_end[];
 *
 * apuWaitBoot();
 * apuUpload(spc_image, 0x0200, (u16)(spc_image_end - spc_image));
 * apuExecute(0x0200);
 * @endcode
 *
 * @warning These calls BLOCK on the APU handshake (every wait is bounded:
 *   each returns 1 instead of hanging when the SPC700 does not answer).
 *   Run them at init, before enabling per-frame work. Do not mix this module with the
 *   snesmod module in one ROM — both own the APU.
 *
 * @author OpenSNES Team
 * @copyright MIT License
 */

#ifndef OPENSNES_APU_H
#define OPENSNES_APU_H

#include <snes/types.h>

/**
 * @brief Block until the IPL ROM signals readiness ($AA/$BB)
 *
 * Call once after reset before any upload. consoleInit() does not touch
 * the APU.
 */
u8 apuWaitBoot(void);   /* 0 = the IPL answered; 1 = no answer within 65 536 polls (at least 0.2 s, about 15 frames from SlowROM) */

/**
 * @brief Upload a memory block into APU RAM via the IPL protocol
 *
 * @param src     Source in ROM/WRAM (far pointer — the bank byte is
 *                honoured, SUPERFREE sections are fine)
 * @param spcAddr Destination address in APU RAM (e.g. 0x0200)
 * @param size    Byte count
 * @return 0 when every byte was acknowledged; 1 when the IPL left one
 *         handshake unanswered for 65 536 polls (at least 0.2 s). The
 *         IPL session is then lost (apuWaitBoot() says whether an IPL is
 *         there at all).
 */
u8 apuUpload(const u8 *src, u16 spcAddr, u16 size);

/**
 * @brief End the upload session and start APU execution
 *
 * The call takes any change of I/O port 0 from the value it showed before
 * the call as the answer: the IPL's echo of the command, or the first
 * write of the program it started, which may come 22 SPC700 cycles after
 * the echo. Until 2026-12-06 it waited for the echo itself, and an NMI or
 * IRQ landing in its wait could hold it past an echo that a program
 * clearing its port 0 at once had already erased: 1 after the whole bound,
 * with the program running.
 *
 * @param spcAddr Entry point in APU RAM (typically the upload base)
 * @return 0 when the IPL acknowledged the jump; 1 when it did not within
 *         65 536 polls (at least 0.2 s).
 *
 * @warning One case still reads as "not started": a program whose first
 *   write to its port 0 ($F4) is the very value the port showed before the
 *   call. After apuUpload() that is the low byte of the last index it sent,
 *   (size - 1) & 0xFF (0xAA right after apuWaitBoot() or apuReset()). Such
 *   a program starts, but the call returns 1 after its bound when an
 *   interrupt hides the IPL's echo from it; write another value first, or
 *   pad the image so that the last index differs.
 */
u8 apuExecute(u16 spcAddr);

/**
 * @brief Hot-swap: return a cooperating APU program to the IPL ROM
 *
 * Writes APU_RESET_MAGIC ($FE) to I/O port 0 and waits until the IPL
 * boot ROM signals ready again. The running APU program must cooperate
 * by polling for the magic and running the APU_CHECK_RESET idiom from
 * templates/memmap_spc700.inc (key off every voice, let the release and
 * the echo fade out, write DSP FLG = $E0, ack on its output ports, jump
 * back to the IPL at $FFC0). The fade makes the swap take 12.5 to 17.5 ms
 * more than the program takes to see the request.
 *
 * FLG = $E0 is soft reset + mute + echo writes off, the value FLG holds
 * at power-on, and what a program should leave before it jumps to the
 * IPL, which never writes FLG (snesdev wiki, S-DSP registers, FLG). So
 * the next program must, like any program started from a cold boot,
 * write FLG ($6C) with bit 7 (soft reset) and bit 6 (mute) clear, and
 * KOFF ($5C) to 0, in its start-up, before its first KON: the DSP polls
 * FLG bit 7 every sample and, while it is set, puts every voice back in
 * Release with an envelope of 0, so a KON written before the bit clears
 * is lost (fullsnes, KON/KOFF notes). The lib's audio driver, the
 * SNESMOD driver and every SPC700 program of the examples do so.
 *
 * On success, upload the next program with apuUpload()/apuExecute() —
 * do NOT call apuWaitBoot() again (apuReset() already consumed the
 * ready handshake).
 *
 * @return 0 when the IPL answered; 1 when the program did not ack and
 *   the IPL did not answer within 8 x 65 536 polls (at least 1.6 s; the
 *   lib's audio driver needs 0.33 s at the worst, when the request lands
 *   during an echo configuration). On a timeout port 0 is written 0, so
 *   a program that polls later does not reset itself; the APU state is
 *   unknown, and apuWaitBoot() says whether an IPL came up after all.
 *
 * @warning Only call it on programs built with APU_CHECK_RESET in their
 *   wait loops (see examples/audio/apu_switch); on any other program it
 *   costs the whole bound and returns 1. On the IPL itself (after
 *   apuWaitBoot(), before apuExecute()) it returns 1 too.
 */
u8 apuReset(void);

/** @brief apuSend3() `done` value: the last exchange is answered by its index only */
#define APU_NO_DONE 0x100

/**
 * @brief Stream data to a running APU program, three bytes an exchange
 *
 * For a program of your own on the SPC700 (started with apuUpload() and
 * apuExecute()) that takes data while it runs, BRR blocks for instance.
 * Exchange i writes its three bytes on $2141, $2142, $2143, THEN its index
 * k(i) on $2140; the program reads the three bytes and answers by writing
 * k(i) back on its port 0 ($F4). apuSend3() waits for that echo before it
 * writes the next exchange, and reads the next exchange's bytes while the
 * SPC700 takes the current one. The receiver loop the tutorial recommends
 * (docs/tutorials/audio_samples.md, section Streaming to your own APU
 * program) takes an exchange in 43 SPC700 cycles, and sets the pace.
 *
 * Indices: k(0) = @p index, k(i+1) = (k(i) + 1) & @p mask (k(0) is not
 * masked). Two conditions the caller keeps, since the echo is told from
 * the previous one by its value alone:
 *  - @p mask is 2^n - 1 (0x01, 0x03, ..., 0xFF): consecutive indices then
 *    always differ (with 0 or a mask such as 0x0E an index can repeat, and
 *    the old echo would pass for the new one);
 *  - port 0 does not already read k(0) when the call starts (it shows what
 *    the program last wrote there: the previous call's last echo, say).
 *
 * @param src   The bytes, 3 x @p count (far pointer: ROM in any bank, RAM,
 *              FAR RAM). They must not run past the end of a bank: in
 *              LoROM the next address after $xx:FFFF is the RAM and I/O of
 *              the next bank. At most 21 845 exchanges (the offset is 16 bits).
 * @param count Exchanges; 0 writes nothing and returns 0.
 * @param index k(0), the index of the first exchange.
 * @param mask  The index mask, 2^n - 1 (see above).
 * @param done  0..255: for the LAST exchange only, this value on port 0 is
 *              taken as an answer too (a program whose "finished" byte may
 *              overwrite the last echo before the CPU reads it). It must
 *              differ from k(count - 2), which port 0 still shows when the
 *              last exchange is written. APU_NO_DONE: the index only.
 * @return 0 when every exchange was answered; 1 when one wait ran out of
 *         65 536 polls: at least 0.2 s (66 master cycles a poll from
 *         FastROM, 82 from SlowROM; the last exchange's poll is 19 CPU
 *         cycles, at least 0.36 s). The exchanges before it were taken.
 *
 * Cost, measured on luna (testing/fixtures/stress/apu_send3, BENCH=1)
 * against that receiver: 931 master cycles an exchange from SlowROM, 917
 * from FastROM (NTSC), of which a quarter to a third is spent polling for
 * the echo; a plain C loop doing the same takes 1 865 and 1 639.
 *
 * Callable from the main thread and from an nmiSet() / nmiSetLag()
 * callback: its scratch is the compiler's, relative to the direct page.
 * One sender of the APU ports at a time: a callback that sends while the
 * main thread is inside apuSend3() (or any other apu call) mixes two
 * streams. Call it from the SNES CPU, not from the SA-1 CPU (the APU ports
 * are not on the SA-1's bus).
 */
u8 apuSend3(const u8 *src, u16 count, u8 index, u8 mask, u16 done);

#endif /* OPENSNES_APU_H */
