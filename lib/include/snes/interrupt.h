/**
 * @file interrupt.h
 * @brief SNES Interrupt Handling
 *
 * Manages NMI (VBlank), IRQ, and other interrupts.
 *
 * @author OpenSNES Team
 * @copyright MIT License
 */

#ifndef OPENSNES_INTERRUPT_H
#define OPENSNES_INTERRUPT_H

#include <snes/types.h>

/* Removed on 2026-10-05 (1.0 plan, lot C): nmiSetBank, irqSetBank.
 * The replacements are in docs/UPGRADING.md; `make check-upgrade` names them. */

/*============================================================================
 * VBlank Callback
 *============================================================================*/

/**
 * @brief VBlank callback function pointer type
 *
 * Functions of this type can be registered with nmiSet() to be called
 * automatically during every VBlank interrupt.
 *
 * The same type as VoidFn (types.h): this name says what the function is
 * for, VoidFn is the generic one, and either can be passed where the other
 * is expected.
 */
typedef void (*VBlankCallback)(void);

/**
 * @brief Register a VBlank callback function
 *
 * The callback runs inside the NMI handler, once per frame the main thread
 * was waiting for — NOT on lag frames (an NMI that arrives while the main
 * loop is still computing skips all VBlank work, this callback included). It
 * runs AFTER the library's own VBlank work: the OAM upload, the text tilemap
 * flush and the background scroll sync have already used part of VBlank. It
 * runs BEFORE the handler waits for the automatic joypad read (about 4 200
 * master cycles from the start of the blank) and reads the pads: padHeld()
 * and padPressed() in the callback still give the previous read, and what
 * the callback does before that read ends takes the place of the wait.
 *
 * @param callback Function to call during VBlank, or NULL to disable (same as
 *                 nmiClear())
 *
 * @warning Inside the callback: never call WaitForVBlank() (it waits for an
 *          NMI that cannot arrive — deadlock); never touch the WRAM data port
 *          $2180-$2183; never use a lib DMA helper while the main thread may
 *          be setting one up (they all share DMA channel 0). Plain C
 *          multiply / divide are safe (the runtime avoids the hardware unit
 *          in NMI context); fixMul and fix32Mul are not.
 *
 * @code
 * void myVBlankHandler(void) {
 *     // DMA transfer, scroll updates, etc.
 * }
 *
 * int main(void) {
 *     consoleInit();
 *     nmiSet(myVBlankHandler);
 *     while (1) {
 *         WaitForVBlank();
 *         // Game logic here
 *     }
 * }
 * @endcode
 *
 * @note A main loop that does work while it waits for the NMI (vblankArm(),
 *       snes/system.h) is interrupted inside that work, not parked in
 *       WaitForVBlank(): the callback then follows nmiSetLag()'s rules.
 * @note Keep callbacks short: VBlank is short and the library has already
 *       spent part of it. `make test-nmi-budget` measures the handler.
 * @note Callback runs with interrupts disabled
 * @note The callback may live in any ROM bank: the bank is taken from the
 *       function pointer. (This note said "must be in bank 0" until
 *       2026-09-20; that was only ever true of irqSet, fixed the same day.)
 *
 * @par What the callback may call
 * The callback runs with the direct page on its own copy of the compiler's
 * scratch registers (`tcc__r0`..`tcc__r10`), so C code and every library
 * routine that reaches them direct-page-relative, as the compiler does,
 * are isolated from the interrupted main thread. Plain `*`, `/` and `%`
 * are callback-safe, here and in an nmiSetLag() callback, at both widths:
 * the 16-bit ones take a software path (`in_nmi_ctx`) with no shared
 * state; the 32-bit multiply takes a software path too, and the 32-bit
 * helpers' result slots (`mul32_hi`, `div32_*`) and the divide's working
 * words are saved by the callback's first 32-bit call and put back after
 * it (fixture `testing/fixtures/stress/rt32_nmi`). What is NOT callback-safe,
 * and says so in its own header: the hardware-multiplier users
 * `fixMul()`, `fixLerp()`, `fix32Mul()`, `fix32Sin()`/`fix32Cos()`; every
 * DSP-1 call (a port protocol); `textLoadFont()`/`textLoadFont4bpp()` (DMA
 * registers written with the callback's data bank); the WRAM data port
 * (`$2180`). Until 2026-10-05 `objCollidObj()`, `mapGetMetaTile()`,
 * `mapGetMetaTilesProp()`, `profileColorStart()`, `dsp1SetCamera()` and
 * `dsp1Raster()` reached the scratch registers with absolute or long
 * addressing, which wrote the main thread's copy through the `$7E`
 * mirror; they are direct-page-relative now (library audit l.21).
 */
void nmiSet(VBlankCallback callback);

/**
 * @brief Clear the VBlank callback
 *
 * Equivalent to nmiSet(NULL).
 */
void nmiClear(void);

/**
 * @brief Register a callback for lag frames
 *
 * A lag frame is a VBlank that arrives while the main loop is still
 * computing (it has not called WaitForVBlank()): the library then skips
 * its VBlank work and the nmiSet() callback, and runs this one instead.
 * Something that must happen every frame whatever the game's load (a
 * palette fade, a raster effect's table swap, a timer the player sees)
 * registers the same function with both:
 *
 * @code
 * nmiSet(tick);       // the frames the main thread waited for
 * nmiSetLag(tick);    // and the others
 * @endcode
 *
 * Cost: none while no lag callback is set (a flag tested on lag frames);
 * the call itself, as nmiSet()'s, when one is.
 *
 * @param callback Function to call on lag frames, or NULL to stop
 *
 * @warning The main thread was interrupted at any instruction, not waiting:
 *          everything nmiSet() forbids, and also
 *          - read only data the main thread has finished writing (a buffer
 *            it swaps, a value it writes in one instruction);
 *          - no DMA on a channel the main thread uses: every library DMA
 *            helper uses channel 0, and the library's own VBlank uploads
 *            channel 7; write the registers of a channel of your own.
 *            The one library upload made for this callback is
 *            vramQueueFlushLag() (snes/vramqueue.h, channel 7): it sends the
 *            VRAM queue's published entries on lag frames;
 *          - no OAM upload, unless the game knows the sprite table
 *            (oamMemory) is complete (below): the main thread may be
 *            halfway through it.
 *
 * @par Uploading the sprites on a lag frame
 * A game whose main loop leaves oamMemory complete between two points it
 * knows (a flag it writes in one instruction) may send it from this
 * callback:
 *   - on a DMA channel of its own, with no HDMA on it;
 *   - write 0 to the word at $2102 first, as the library's NMI does (or
 *     your sprite priority rotation), then transfer 544 bytes to $2104;
 *   - do it first in the callback: the transfer takes 4 352 master cycles
 *     of the blank. vramQueueFlushLag() after it measures what is left;
 *   - the main thread must not be in dmaCopyOam() or oamUpdate(), nor
 *     writing $2102-$2104 itself;
 *   - every oamSet*() raises oam_update_flag and your upload does not lower
 *     it: the next frame the main thread waits for sends oamMemory as it is
 *     then. If that table may already be the next picture's, write
 *     `oam_update_flag = 0` once it is built and send it yourself at both
 *     places;
 *   - the dynamic sprite engine's tiles do not follow: its flush does not
 *     run on a lag frame.
 *
 * @par Scroll and joypads on a lag frame
 * - Scroll: the callback may write the BG scroll registers itself (low
 *   byte, then high; a vertical offset as y - 1) for the backgrounds the
 *   main thread does not mark for the NMI. bgSetScroll(), bgSetScrollX(),
 *   bgSetScrollY(), bgInit(), a setMode() that enters or leaves modes 2, 4
 *   and 6 (BG3) and the stop of an HDMA wave on a scroll register mark one,
 *   and the next frame the main thread waits for writes the library's value
 *   over yours. bgGetScrollX() / bgGetScrollY() do not see your writes.
 *   The scroll registers share write latches: the main thread must not be
 *   writing them, or the Mode 7 matrix, outside the blank with the screen
 *   on.
 * - Joypads: padHeld() and padPressed() keep the last read of a frame the
 *   main thread waited for. The callback may read $4218-$421B itself, once
 *   REG_HVBJOY bit 0 is clear (the automatic read has started by the time
 *   the callback runs: it was entered on line 225, dot 291 to 306, on
 *   NTSC). This changes nothing in what padPressed() reports later. The read
 *   ends about three lines after that entry: a callback that waits for it
 *   takes those cycles from the main loop on every lag frame.
 * @note The library's VBlank work (OAM, text, scroll, joypads) does not run
 *       on a lag frame, with or without this callback.
 */
void nmiSetLag(VBlankCallback callback);

/*============================================================================
 * Hardware IRQ (H/V timer)
 *============================================================================*/

/** @brief Fire an IRQ when the H counter reaches the HTIME value (every scanline). */
#define IRQ_HTIMER 0x10
/** @brief Fire an IRQ when the V counter reaches the VTIME value (once per frame). */
#define IRQ_VTIMER 0x20

/**
 * @brief Install a raw hardware IRQ handler (H/V timer interrupts)
 *
 * The crt0 IRQ vector does a single `JML [irq_callback]` into your handler —
 * nothing is saved, acknowledged, or set up for you. This is deliberate:
 * an H-timer IRQ fires EVERY SCANLINE (~15.7 kHz) and cannot afford a C
 * prologue, so the SDK imposes zero overhead and zero policy.
 *
 * @warning ASM handlers only. The handler contract:
 *   - Save and restore every register it touches (A/X/Y, DP, DBR — the
 *     interrupted code is arbitrary C). P is restored by RTI automatically.
 *   - Set the data bank before any 16-bit-address read or write (`phb`,
 *     then `pea $0000 / plb / plb`): on entry it is whatever the
 *     interrupted code left, which is `$00` in compiled C but the
 *     destination's bank inside `memcpy`, `memmove`, `memset` and the
 *     decompressors, which move blocks with the data bank changed.
 *   - Read REG_TIMEUP ($4211) to acknowledge the IRQ, or it re-fires forever.
 *   - Return with `rti`.
 *   - After any `rep`/`sep`, add explicit `.ACCU`/`.INDEX` directives
 *     (WLA-DX tracking rule).
 *   A C function pointer passed here WILL corrupt the main thread —
 *   cc65816 C prologues assume the tcc register file, which the raw
 *   vector does not bank-switch (unlike the NMI path's DP isolation).
 *
 * @warning The handler must not call the compiler's runtime (`tcc_mul32`,
 *   `tcc_udivmod32`, ...) nor use the hardware multiplier/divider
 *   ($4202-$4217): the interrupted main thread may be in the middle of a
 *   multiply or a divide, and the runtime's interrupt protection covers the
 *   NMI callbacks only. Measured: a handler doing a hardware multiply on every scanline
 *   made 9 369 of 10 000 main-thread 32-bit products wrong.
 *
 * @warning A handler that fires general DMA owns that channel: don't call
 *   lib DMA helpers (dmaCopyVram etc.) from the main loop while such a
 *   handler is armed — the channel registers are shared state.
 *
 * @param handler Address of the ASM handler (see examples/color/
 *                hicolor_1792/irq_stream.asm for the canonical shape)
 */
void irqSet(void *handler);

/**
 * @brief Restore the default IRQ handler (acknowledge + return)
 */
void irqClear(void);

/**
 * @brief Set the H-timer target (0-339 dots)
 *
 * With IRQ_HTIMER enabled, the IRQ fires at this horizontal position on
 * every scanline. Values near the end of the visible line (e.g. 190) let
 * a short handler's PPU writes land in H-blank.
 */
void irqSetHTimer(u16 h);

/**
 * @brief Set the V-timer target (0-261 scanlines NTSC)
 *
 * With IRQ_VTIMER enabled, the IRQ fires once per frame at this scanline
 * (combined with IRQ_HTIMER: at that exact H/V position).
 */
void irqSetVTimer(u16 v);

/**
 * @brief Enable H/V timer IRQs and unmask interrupts (CLI)
 *
 * Sets the requested timer bits in the NMITIMEN shadow (NMI and auto-joypad
 * bits are preserved) and clears the CPU I flag. Install the handler with
 * irqSet() and program the timer with irqSetHTimer()/irqSetVTimer() BEFORE
 * calling this.
 *
 * @param flags IRQ_HTIMER, IRQ_VTIMER, or both
 */
void irqEnable(u8 flags);

/**
 * @brief Disable H/V timer IRQs
 *
 * Clears both timer bits in the NMITIMEN shadow. The I flag is left clear —
 * with no timer source enabled, no IRQ can fire.
 */
void irqDisable(void);

#endif /* OPENSNES_INTERRUPT_H */
