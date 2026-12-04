/**
 * @file vramqueue.h
 * @brief A queue of VRAM uploads, filled during the frame and sent in VBlank
 *
 * A game that streams graphics during play — sprite frames, the rows and
 * columns of a scrolling map — makes several small VRAM transfers in each
 * VBlank. One dmaCopyVram() call per transfer costs about as much to set up
 * from C as it does to run for 128 bytes, and the VBlank is short. Here a
 * transfer is noted while the frame is computed, when time is not short,
 * and all of them are sent in VBlank by one assembly routine:
 *
 * @code
 * #include <snes/vramqueue.h>          // and `vramqueue` in LIB_MODULES
 *
 * // during the frame, wherever the game decides something must reach VRAM
 * if (vramQueueFree() >= 4) {
 *     vramQueuePush(frame_tiles,        0x0000, 128, VRAM_QUEUE_ROW);
 *     vramQueuePush(frame_tiles + 512,  0x0100, 128, VRAM_QUEUE_ROW);
 *     // ...
 * }
 *
 * WaitForVBlank();
 * vramQueueFlush();                    // first thing in VBlank
 * @endcode
 *
 * **What it buys is VBlank time, not time.** Noting an entry is a call
 * too, so in total the queue costs more than the dmaCopyVram() calls it
 * replaces. But six 128-byte transfers called directly put 15,900 master
 * cycles in the VBlank, and queued only 10,600 — 8 per byte plus about 740
 * per entry, the call to the flush included (`devtools/libbench`, rows
 * `vramc` and `vramq`).
 *
 * **The budget is yours to keep.** A VBlank is about 49,000 master cycles
 * and the NMI handler takes the first 5,000 to 8,000 of them. What does
 * not fit lands in active display,
 * where the PPU ignores it: no error, missing tiles. vramQueueCost() says
 * what the entries already queued will take, whichever module queued them.
 *
 * **Lag frames can send too, if you say so.** A step of the main loop that
 * lasts three frames leaves two VBlanks unused: the NMI finds the main thread
 * still computing and skips its VBlank work. vramQueuePublish() marks the
 * entries queued so far as ready; vramQueueFlushLag(), called from your
 * nmiSetLag() callback, sends them on those frames, as far as each blank
 * allows. See vramQueuePublish() for the loop and its rules.
 *
 * Request and first user: issue #165.
 */

#ifndef OPENSNES_VRAMQUEUE_H
#define OPENSNES_VRAMQUEUE_H

#include <snes/types.h>

/**
 * @brief Transfers the queue holds
 *
 * 32 unless the project's Makefile says otherwise (`VRAM_QUEUE_MAX := 64`,
 * 1 to 255): the build gives the C files this value and sizes the queue's
 * arrays to it (templates/vramqueue_ram.asm). Each entry takes 12 bytes of
 * the C RAM band ($0000-$1FFF). vramQueueFlush() sends every entry in one
 * call; vramQueueFlushUntil() sends what ends before a given scanline.
 */
#ifndef VRAM_QUEUE_MAX
#define VRAM_QUEUE_MAX     32
#endif

/** @brief Step after each word: the next VRAM word (a row, tiles) */
#define VRAM_QUEUE_ROW     0x80
/** @brief Step after each word: 32 words on (a column of a 32-wide tilemap) */
#define VRAM_QUEUE_COLUMN  0x81

/* The queue itself (vramqueue.asm): six arrays of words, one entry each. */
extern u16 vram_queue_src[VRAM_QUEUE_MAX];
extern u16 vram_queue_bank[VRAM_QUEUE_MAX];
extern u16 vram_queue_addr[VRAM_QUEUE_MAX];
extern u16 vram_queue_size[VRAM_QUEUE_MAX];
extern u16 vram_queue_step[VRAM_QUEUE_MAX];
extern u16 vram_queue_cum[VRAM_QUEUE_MAX];  /* vram_queue_cost up to each entry */
extern u16 vram_queue_count;
extern u16 vram_queue_cost;
/** @brief Pushes refused since power-on (queue full): 0 on a healthy run.
 *  Counted whether or not the caller reads the return value; a test reads
 *  it from WRAM. Wraps at 65536. */
extern u16 vram_queue_refused;
/** @brief Entries a lag frame may send (vramQueuePublish()); 0: none.
 *  Written by the main thread only. */
extern u16 vram_queue_published;
/** @brief Entries from the head already sent by vramQueueFlushLag(); set
 *  back to 0 by vramQueueFlush(), vramQueueFlushUntil(), vramQueueReclaim()
 *  and vramQueueClear(). Written by the lag-frame NMI otherwise. */
extern u16 vram_queue_sent;

/** @brief Entries still free
 *
 * The entries a lag frame sent (vramQueueFlushLag()) still count as taken
 * until vramQueueReclaim() or the next flush gives them back. */
#define vramQueueFree() (VRAM_QUEUE_MAX - vram_queue_count)

/**
 * @brief What one entry costs the flush beyond its bytes, in bytes
 *
 * The flush spends 8 master cycles per byte and, in its loop, 619 per entry
 * (SlowROM; 560 with USE_FASTROM): 619 / 8 is 77 bytes' worth, rounded up.
 */
#define VRAM_QUEUE_ENTRY_COST  80

/**
 * @brief VBlank cost of what is queued, in bytes: each entry's size plus
 *        VRAM_QUEUE_ENTRY_COST
 *
 * Kept by vramQueuePush() and vramQueuePushSprite(), set to 0 by
 * vramQueueFlush(), to the cost of what is left by vramQueueFlushUntil();
 * it stops at 0xFFFF rather than wrap. Multiply by 8 for
 * master cycles. A module that streams what is left of the VBlank checks it
 * against its own budget before each push:
 *
 * @code
 * // a 32x32 frame: four strips of 128 bytes
 * while (next < wanted && vramQueueCost() + 512 + 4 * VRAM_QUEUE_ENTRY_COST <= BUDGET) {
 *     vramQueuePushSprite(frame_src[next], frame_dst[next], 32);
 *     next++;
 * }
 * @endcode
 *
 * A count written by hand (`vram_queue_count = 0`) leaves it as it was
 * until the next flush; vramQueueClear() empties the queue and the cost
 * together.
 *
 * The entries a lag frame sent (vramQueueFlushLag()) still count until
 * vramQueueReclaim() or the next flush takes them out.
 */
#define vramQueueCost() (vram_queue_cost)

/**
 * @brief Note one transfer for the next vramQueueFlush()
 *
 * @param src   Source bytes (ROM, plain RAM or FAR RAM)
 *              The queue keeps the POINTER: the bytes are read at the
 *              flush, not here. They must not change before
 *              vramQueueFlush(); a buffer filled again before the flush
 *              sends its last contents for every entry that points to it.
 * @param addr  VRAM word address
 * @param size  Bytes (even; an entry of 0 bytes is skipped by the flush)
 * @param step  VRAM_QUEUE_ROW or VRAM_QUEUE_COLUMN
 * @return 1, or 0 when the queue is full: nothing was noted
 */
u16 vramQueuePush(const u8 *src, u16 addr, u16 size, u16 step);

/**
 * @brief vramQueuePush(), if it fits a budget you give: the guard written once
 *
 * Notes the transfer only when `vramQueueCost() + size + VRAM_QUEUE_ENTRY_COST
 * <= budget` and the queue has a free entry. Otherwise returns 0 and changes
 * nothing, **and does not count a refusal** (`vram_queue_refused` is for a
 * queue that was full, not for a transfer that waits for the next frame). The
 * budget is yours: deciding what each module may spend stays with the game;
 * this only does the test and the push together.
 *
 * @code
 * // before: the guard by hand, every time
 * if (vramQueueFree() && vramQueueCost() + 128 + VRAM_QUEUE_ENTRY_COST <= BUDGET)
 *     vramQueuePush(row, addr, 128, VRAM_QUEUE_ROW);
 * // after
 * if (!vramQueuePushWithin(row, addr, 128, VRAM_QUEUE_ROW, BUDGET))
 *     retry_next_frame = 1;
 * @endcode
 *
 * @param src, addr, size, step  As vramQueuePush()
 * @param budget  Most the queue may cost, in vramQueueCost()'s unit (bytes +
 *                VRAM_QUEUE_ENTRY_COST an entry)
 * @return 1 if noted, 0 if it did not fit
 */
u16 vramQueuePushWithin(const u8 *src, u16 addr, u16 size, u16 step, u16 budget);

/**
 * @brief Note one frame of a streamed sprite: all its strips in one call
 *
 * A sprite frame in OBJ VRAM is `size_px / 8` rows of tiles; each row is a
 * strip of `size_px * 4` bytes (at 4 bpp), and the rows are 16 tiles apart:
 * 512 bytes in the sheet, 256 words in VRAM. That is the layout
 * `opensnes-sprite sheet` writes (a 128-pixel-wide raster) and the one OBJ
 * VRAM expects. This notes the 1, 2, 4 or 8 strips of one frame.
 *
 * @param src      First byte of the frame in the sheet (its top-left tile).
 *                 The frame must not straddle a bank boundary.
 *                 Read at the flush, like vramQueuePush(): the bytes
 *                 must not change before vramQueueFlush().
 * @param addr     VRAM word address of the frame's top-left tile
 * @param size_px  Width and height of the sprite: 8, 16, 32 or 64
 * @return 1, or 0 when the strips do not all fit in the queue (none is
 *         noted) or size_px is under 8
 */
u16 vramQueuePushSprite(const u8 *src, u16 addr, u16 size_px);

/**
 * @brief vramQueuePushSprite(), if the whole frame fits a budget you give
 *
 * Notes every strip of the frame only when `vramQueueCost() + (size_px / 8)
 * * (size_px * 4 + VRAM_QUEUE_ENTRY_COST) <= budget` and all the strips fit
 * in the queue (288 for a 16x16 frame, 832 for a 32x32 one). Otherwise
 * returns 0 and changes nothing, **and does not count a refusal**
 * (`vram_queue_refused` is for a queue that was full, not for a frame that
 * waits for the next one): that is what sets it apart from
 * vramQueuePushSprite(), which counts its refusals. A sum past $FFFF is a
 * refusal, never a wrap. The budget is yours: deciding what each module may
 * spend stays with the game; this only does the test and the push together.
 *
 * @code
 * // before: the guard by hand, every time
 * if (vramQueueCost() + 2 * (64 + VRAM_QUEUE_ENTRY_COST) <= BUDGET
 *     && vramQueueFree() >= 2)
 *     vramQueuePushSprite(frame, addr, 16);
 * // after
 * if (!vramQueuePushSpriteWithin(frame, addr, 16, BUDGET))
 *     retry_next_frame = 1;
 * @endcode
 *
 * @param src, addr, size_px  As vramQueuePushSprite()
 * @param budget  Most the queue may cost, in vramQueueCost()'s unit (bytes +
 *                VRAM_QUEUE_ENTRY_COST an entry)
 * @return 1 if every strip was noted, 0 if the frame did not fit (nothing
 *         noted) or size_px is under 8
 */
u16 vramQueuePushSpriteWithin(const u8 *src, u16 addr, u16 size_px, u16 budget);

/**
 * @brief Send every queued transfer to VRAM and empty the queue
 *
 * One DMA per entry, on channel 0. Call it in VBlank — right after
 * WaitForVBlank() — or in force blank: it writes VRAM. With an empty queue
 * it returns at once. VMAIN is left at $80, as the rest of the library
 * leaves it.
 *
 * Entries a lag frame already sent (vramQueueFlushLag()) are not sent
 * again. The routine cancels any publication (vramQueuePublish()) before
 * it reads the queue.
 *
 * @warning Main thread only. Not from an NMI callback: the main code may be
 *          in the middle of a vramQueuePush() (the entry would be half
 *          written) or of a DMA setup on channel 0. On lag frames, use
 *          vramQueuePublish() and vramQueueFlushLag().
 */
void vramQueueFlush(void);

/**
 * @brief Send the queued transfers that end before a scanline; keep the rest
 *
 * Reads the vertical counter once, turns the lines left before @p line
 * into a budget (165 bytes of vramQueueCost() a line: 1324 master cycles,
 * the DRAM refresh taken out), and sends the entries in queue order while
 * their running cost fits. The first one that does not fit stops it: the
 * entries left move to the head of the queue **in the same order** and go
 * first at the next flush, so a VRAM address pushed twice still receives
 * the second transfer last. Use it to fill every VBlank whatever the NMI
 * took, and push beyond a safe budget.
 *
 * - The vertical blank ends after line 261 (NTSC) or 311 (PAL): pass 262
 *   or 312 to use all of it, less to keep a margin. A blank begins at line
 *   225, or 240 with overscan.
 * - Outside the vertical blank (HVBJOY bit 7 clear) it sends nothing: a
 *   flush called late, in a lag frame, does not write into active display.
 *   In force blank use vramQueueFlush().
 * - What is left stays queued: its sources are read at a later flush, so a
 *   RAM buffer behind a kept entry must not change until then (ROM is
 *   safe). vramQueueFree() counts the entries left as taken, and
 *   vramQueueCost() is their cost.
 * - The routine itself costs VRAM_QUEUE_UNTIL_COST bytes of the budget up
 *   to its first transfer, whatever the queue's length (the cut is found
 *   by halving).
 * - **@p line bounds the transfers, not the return.** When entries are
 *   left, the routine moves them to the head of the queue after its last
 *   transfer and before it returns: about 1 000 master cycles an entry left
 *   (850 with USE_FASTROM). 10 entries left return 8 lines after the last
 *   transfer, 28 left 20 lines after it: past the blank when the transfers
 *   ran to its end. With nothing left, or nothing sent, it returns within
 *   400 cycles. So do not count on any blank after this call: a palette,
 *   OAM or VRAM transfer of your own goes **before** it (the counter it
 *   reads then accounts for the time yours took). A lower @p line does not
 *   help: it sends less and leaves more to move.
 * - It reads the H/V counter: a Super Scope or light-gun latch read later
 *   in the same frame sees this one.
 * - Entries a lag frame already sent (vramQueueFlushLag()) are not sent
 *   again: they leave the queue with the others sent, the budget counted
 *   after them. The routine cancels any publication before it reads the
 *   queue; publish again after it if lag frames should send what is left.
 *
 * @param line  Scanline by whose start the transfers must be over (0:
 *              send nothing; the same as vramQueueReclaim())
 * @return      Entries left in the queue
 *
 * @warning Main thread only, as vramQueueFlush(). On lag frames, use
 *          vramQueuePublish() and vramQueueFlushLag().
 */
u16 vramQueueFlushUntil(u16 line);

/** @brief Bytes of the budget vramQueueFlushUntil() spends before its first transfer */
#define VRAM_QUEUE_UNTIL_COST  184

/**
 * @brief Let lag frames send the entries queued so far
 *
 * A main loop that waits for the VBlank, flushes, then computes for three
 * frames uses one VBlank in three: on the two others the NMI finds the main
 * thread busy and does nothing (a lag frame). Published entries can be sent
 * on those frames by vramQueueFlushLag(), called from the game's nmiSetLag()
 * callback. Publishing is one 16-bit store of the count: the entries queued
 * at that instant, and only those, may go. Publish again to add the ones
 * pushed since.
 *
 * @code
 * static void on_lag(void) { vramQueueFlushLag(262); }   // 312 in PAL
 * ...
 * nmiSetLag(on_lag);
 * while (1) {
 *     WaitForVBlank();
 *     vramQueueFlushUntil(262);   // what lag frames sent is not sent again
 *     vramQueuePublish();         // what is left may go on lag frames
 *     long_step();                // three frames: two lag frames send
 *     vramQueueReclaim();         // their entries leave the queue, and their cost
 *     push_within_budget();       // guards see only what is really left
 * }
 * @endcode
 *
 * Which entries get the lag frames' bandwidth: those published. Entries
 * pushed during the step wait for the next main flush unless the step
 * publishes again once they are complete (a push and then
 * vramQueuePublish(), as often as wanted: each publication covers
 * everything queued so far). The loop above publishes at the top only:
 * lag frames then send what the top flush left, and what is pushed after
 * vramQueueReclaim() waits for the next top.
 *
 * The contract, while a publication is pending (from this call to the next
 * vramQueueFlush(), vramQueueFlushUntil(), vramQueueReclaim() or
 * vramQueueClear()):
 * - **A published entry's source must be complete**: its bytes may be read
 *   at any VBlank from now on. Do not change a RAM buffer behind a
 *   published entry until a main flush has dropped it.
 * - **The main thread must not write VRAM itself** with the screen on
 *   (dmaCopyVram(), dmaFillVRAM(), REG_VMDATA...): a lag frame changes
 *   VMADD and VMAIN, which cannot be read back to be restored. After
 *   setScreenOff() lag frames send nothing, so a load in force blank is
 *   safe. It must not use DMA channel 7 nor latch or read the H/V counters
 *   either (vramQueueFlushLag() latches them).
 * - **Published tiles may appear before the OAM and scroll of the same
 *   loop turn**: they reach VRAM on a lag frame, the sprites and scroll
 *   that use them on the next VBlank the main thread waits for. Publish
 *   tiles that may show early (new frames in slots nothing displays yet,
 *   rows outside the visible area), or wait until the OAM and scroll go
 *   with them.
 * - vramQueueCost() and vramQueueFree() still count the entries a lag
 *   frame sent until vramQueueReclaim() or the next flush.
 * - Empty the queue with vramQueueClear(), not `vram_queue_count = 0`: a
 *   count written by hand while a publication is pending lets the lag
 *   frames see entries pushed after it as the published ones once the
 *   count is back above the publication.
 *
 * A project that never calls it behaves as before: vramQueueFlushLag()
 * sends nothing while nothing is published. Added cost, measured on luna
 * with six 128-byte entries: about 200 master cycles a vramQueueFlush(),
 * about 520 a vramQueueFlushUntil().
 */
void vramQueuePublish(void);

/**
 * @brief From the nmiSetLag() callback: send what is published, to a scanline
 *
 * Sends, in queue order, the published entries (vramQueuePublish()) not
 * sent yet that end before scanline @p line begins, on DMA channel 7, with
 * vramQueueFlushUntil()'s budget (165 bytes of vramQueueCost() a line, less
 * VRAM_QUEUE_LAG_COST for the routine up to its first transfer). It only
 * advances `vram_queue_sent`: the count, the cost and the entries are the
 * main thread's, which may be in the middle of a vramQueuePush(). The next
 * main flush, or vramQueueReclaim(), drops the entries it sent.
 *
 * Sends nothing:
 * - while nothing is published, or the count is below the publication;
 * - after setScreenOff() (the library's own record of force blank:
 *   INIDISP cannot be read back, so a screen turned off by writing
 *   REG_INIDISP directly, or by an HDMA to INIDISP, is not seen);
 * - outside the vertical blank (HVBJOY bit 7).
 *
 * It reads the H/V counter (STAT78, SLHV, OPVCT). DMA channel 7 is the NMI
 * handler's (hdma.h: never HDMA), and the main thread may be in the middle
 * of programming channel 0. VMAIN is left at $80 when something was sent.
 *
 * @param line  Scanline by whose start the transfers must be over: 262
 *              (NTSC) or 312 (PAL) for the whole blank
 * @return      Entries sent by this call
 *
 * @warning From an nmiSetLag() callback only (an nmiSet() callback works
 *          too, but there the main flush that follows does the same job).
 *          Never from the main thread.
 */
u16 vramQueueFlushLag(u16 line);

/** @brief Bytes of the budget vramQueueFlushLag() spends before its first transfer */
#define VRAM_QUEUE_LAG_COST  184

/**
 * @brief Drop the entries lag frames sent; give back their slots and cost
 *
 * Cancels the publication first (a lag frame landing anywhere in the call
 * then sends nothing), drops the entries vramQueueFlushLag() sent, moves
 * the others to the head of the queue in order, and sets vramQueueCost()
 * and vramQueueFree() to what is really left. Sends nothing and touches
 * no PPU register: call it at any time, typically after a long step and
 * before budget-guarded pushes. Publish again afterwards if lag frames
 * should go on sending.
 *
 * @return Entries left in the queue
 */
u16 vramQueueReclaim(void);

/**
 * @brief Empty the queue, publication included
 *
 * Cancels the publication, then sets the count, the cost and the sent
 * entries to 0. Use it instead of writing `vram_queue_count = 0`.
 */
void vramQueueClear(void);

#endif /* OPENSNES_VRAMQUEUE_H */
