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
 * @param spcAddr Entry point in APU RAM (typically the upload base)
 * @return 0 when the IPL acknowledged the jump; 1 when it did not within
 *         65 536 polls (at least 0.2 s).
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

#endif /* OPENSNES_APU_H */
