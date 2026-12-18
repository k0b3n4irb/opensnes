/**
 * @file system.h
 * @brief SNES System Variables (crt0.asm exports)
 *
 * Declares variables defined in crt0.asm that are commonly needed
 * by game code. Including <snes.h> automatically includes this header.
 *
 * @author OpenSNES Team
 * @copyright MIT License
 */

#ifndef OPENSNES_SYSTEM_H
#define OPENSNES_SYSTEM_H

#include <snes/types.h>

/*============================================================================
 * OAM (Sprite) Buffer
 *============================================================================*/

/**
 * @brief Hardware OAM buffer (544 bytes at $7E:0300)
 *
 * This buffer is DMA'd to OAM hardware during VBlank by the NMI handler
 * when oam_update_flag is set.
 *
 * Layout:
 * - Bytes 0-511: 4 bytes per sprite (128 sprites)
 *   - offset+0: X position (low 8 bits)
 *   - offset+1: Y position
 *   - offset+2: Tile number (low 8 bits)
 *   - offset+3: Attributes (vhoopppc)
 * - Bytes 512-543: 2 bits per sprite (X high bit, size select)
 *
 * @note Defined in crt0.asm. Used by oamSetFast()/oamSetXYFast() macros.
 */
extern u8 oamMemory[];

/**
 * @brief OAM DMA trigger flag
 *
 * Set to 1 to request OAM buffer DMA during the next VBlank.
 * The NMI handler clears this after the transfer.
 *
 * @note Defined in crt0.asm. WaitForVBlank() does NOT set it: every
 *       OAM-mutating function of sprite.h (and the oamSetFast macros) sets it
 *       itself, and code that writes oamMemory[] directly must do the same —
 *       otherwise the change never reaches the PPU.
 */
extern volatile u8 oam_update_flag;

/*============================================================================
 * VBlank Synchronization
 *============================================================================*/

/**
 * @brief Main-thread / NMI handshake flag — write it only through vblankArm()
 *
 * WaitForVBlank() sets it to 1 ("the main thread is ready") and sleeps; the
 * NMI handler does its VBlank work only when it finds 1, then clears it to 0,
 * which is what wakes WaitForVBlank(). An NMI that finds 0 is a lag frame: it
 * counts it and skips all VBlank work, the user callback included. There is
 * no stale flag to clear. Raise it from user code only with vblankArm(), by
 * its rules (below); any other write (a 0 above all) breaks the handshake.
 *
 * @note Defined in crt0.asm.
 */
extern volatile u8 vblank_flag;

/**
 * @name Work done while the main thread waits for the NMI
 *
 * WaitForVBlank() says "ready" and sleeps until the NMI. A game that has
 * work it can cut into short slices (a stream, a decompressor) can use the
 * time left before the VBlank instead: it says "ready" first, runs slices
 * while the NMI has not come, then waits without saying it again.
 *
 * @code
 * static u8 scanline(void) {           // the V counter's low byte
 *     (void)REG_STAT78;                // OPVCT's read toggle back to the low byte
 *     (void)REG_SLHV;                  // latch H and V (WRIO bit 7 set, as the library leaves it)
 *     return REG_OPVCT;
 * }
 *
 * while (1) {
 *     WaitForVBlank();
 *     gameFrame();                     // the frame's own work, OAM and scroll included
 *     vblankArm();                     // from here the NMI may come and do the VBlank work
 *     while (scanline() < 218          // the scanline FIRST (see below) ...
 *            && !vblankPassed()) {     // ... then the flag
 *         streamSlice();               // short: it ends before the NMI's line
 *     }
 *     vblankWaitArmed();               // not WaitForVBlank()
 * }
 * @endcode
 *
 * The NMI does its usual work when it comes after vblankArm(): OAM,
 * tilemap and scroll uploads, the nmiSet() callback, the joypads;
 * frame_count counts it and it is not a lag frame. If the frame's own work
 * ran past the NMI (vblankArm() after it), that NMI was a lag frame as with
 * WaitForVBlank() called late, and vblankWaitArmed() waits for the next one.
 *
 * Rules, between vblankArm() and the NMI:
 * - the main thread touches nothing the NMI touches: no oamSet*() or
 *   oamMemory[] write, no text or tilemap write, no bgSetScroll*(), no
 *   vramQueuePush(), no pad state, nothing the nmiSet() callback reads.
 *   What the frame shows is finished before vblankArm();
 * - it calls nothing that waits for the VBlank (WaitForVBlank() and every
 *   function that calls it): it raises the flag again, and when the NMI
 *   came since the last test of vblankPassed() it sleeps until the next
 *   one, a whole frame lost;
 * - in a loop of slices, read the scanline FIRST, then test the flag: the
 *   other order lets an NMI that lands between the two tests start a slice
 *   after the VBlank work, on a line the test can no longer tell from the
 *   next frame's (V low byte wrapped, a long NMI);
 * - the NMI may interrupt a slice: a slice is code that tolerates being
 *   interrupted anywhere, and the nmiSet() callback runs with the main
 *   thread interrupted at any instruction, so it follows the rules of an
 *   nmiSetLag() callback (snes/interrupt.h): no DMA channel the slice
 *   uses, no data the slice is halfway through.
 *
 * Cost: macros, no function call. vblankArm() is one store, vblankPassed()
 * one load and test of vblank_flag, vblankWaitArmed() that test in a loop.
 * Measured on luna (fixture testing/fixtures/stress/vblank_armed, 224
 * frames whose own work ends up to two scanlines before the NMI, NTSC and
 * PAL): this form is late on no frame; slices then WaitForVBlank() are late
 * on 63 (NTSC) and 50 (PAL), each a lag frame; vblankArm(), slices, then
 * WaitForVBlank() on 73 and 58, and none of those is counted as a lag
 * frame (the NMI did its work, the `wai` slept through the next one).
 * @{
 */

/**
 * @brief Say "the main thread is ready": the NMI does its VBlank work
 *        whenever it comes
 *
 * Sets vblank_flag to 1, as WaitForVBlank() does, without waiting. Follow it
 * with vblankWaitArmed(), never with WaitForVBlank().
 */
#define vblankArm()        ((void)(vblank_flag = 1))

/**
 * @brief True once the NMI armed by vblankArm() has done its VBlank work
 *
 * vblank_flag back to 0. Before any vblankArm() it is true too.
 */
#define vblankPassed()     (vblank_flag == 0)

/**
 * @brief Wait for the NMI armed by vblankArm(), without raising the flag again
 *
 * A busy loop on vblank_flag, no `wai`: a `wai` after a test of the flag
 * would sleep a whole frame when the NMI lands between the two. Returns at
 * once when the NMI already came (or nothing was armed).
 */
#define vblankWaitArmed()  do { while (vblank_flag) {} } while (0)

/** @} */

/**
 * @brief Frame counter incremented every VBlank by the NMI handler
 *
 * Counts total frames since boot (including lag frames).
 * Useful for timing, animation, and elapsed-time calculations.
 *
 * @note Defined in crt0.asm.
 */
extern volatile u16 frame_count;

#endif /* OPENSNES_SYSTEM_H */
