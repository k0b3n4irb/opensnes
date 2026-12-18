/**
 * @file apustream.h
 * @brief Stream data from ROM to APU RAM with HDMA, during the picture
 *
 * The IPL upload (apu.h) and a driver's own transfer loop keep the CPU busy
 * for every byte. This module hands the job to three HDMA channels: on every
 * line of the picture they write one *row* (three data bytes and a row
 * number) to the APU ports, and a receiver on the SPC700 stores the rows it
 * is waiting for. The CPU only rewrites the HDMA tables, once a frame, from
 * the receiver's acknowledge: 3 to 8 scanlines in the vblank (up to about
 * 2 500 dots in NTSC, where it also holds a header for the receiver to
 * re-arm), and the table build during the picture. Measured on luna (devtools/apustreambench):
 * 460 to 535 bytes a frame in NTSC, 479 to 590 in PAL, with a receiver that
 * does no work of its own; less when a driver's tick keeps it deaf, and how
 * much less depends on where the tick falls against the picture (404 to 442
 * in NTSC and 404 to 590 in PAL with 2 860 SPC700 cycles of work a tick, 295
 * to 348 and 280 to 479 with 7 000). The module holds a header longer where
 * the receiver can re-arm after its tick: where it predicts the tick in
 * NTSC, at the top of the picture after a picture that received nothing in
 * PAL.
 *
 * ## Who calls what, and when
 *
 * | Call | When | Cost |
 * |---|---|---|
 * | apuStreamLoadReceiver() | once, at boot (blocks on the IPL) | the upload |
 * | apuStreamInit() | once, after the receiver runs, main thread | handshake, channels on |
 * | apuStreamPush() | any time in the main loop | a few hundred cycles |
 * | apuStreamOrder() | any time in the main loop | under a hundred cycles |
 * | apuStreamVblank() | every frame, in the vblank: from an nmiSet() callback, or right after WaitForVBlank() | 3-8 lines (ends by line 238 NTSC, 240 with orders) |
 * | apuStreamUpdate() | every frame, during the picture, after apuStreamVblank() | 10-30 lines |
 *
 * A frame where apuStreamVblank() is not called, or comes too late (after
 * line 258 NTSC / 308 PAL), or where apuStreamUpdate() has not finished,
 * simply replays the previous table: the stream slows down, it does not
 * break.
 *
 * @code
 * #include <snes/apustream.h>
 * #include "voice.inc"             // opensnes-apustream output: voice_entries[]
 *
 * static const ApuStreamConfig cfg = { 1, 2, 3, 0, 0 };
 *
 * apuStreamLoadReceiver();
 * apuStreamInit(&cfg);
 * for (i = 0; i < VOICE_ENTRIES; i++)
 *     apuStreamPush(&voice_entries[i], 0);
 * while (1) {
 *     WaitForVBlank();
 *     apuStreamVblank();
 *     apuStreamUpdate();
 *     // game logic
 * }
 * @endcode
 *
 * ## Entries
 *
 * An entry is m rows (1 to 63) to one destination: 3m bytes stored at
 * D..D+3m-1 in APU RAM. In ROM it is those 3m bytes as they are, and a
 * header record (D, 2m, and a pad byte the module never reads: 4 bytes, or 3)
 * in the same ROM bank. Entries with the same
 * destination and length share one header. `opensnes-apustream` cuts a file
 * into entries and writes the ROM data, the headers and an ApuStreamEntry
 * table (docs/tools/opensnes-apustream.md); a transfer of n bytes needs
 * n >= 3 (the last entry overlaps its neighbour instead of writing past the end).
 *
 * The tick guard: apuStreamPush(entry, tick) holds the entry until the
 * receiver's tick count (apuStreamTicks()) reaches `tick` (compared modulo
 * 65536 as a signed difference). Use it so that a buffer still being played
 * is not overwritten. It is checked on the CPU, never sent.
 *
 * Entries go out in push order within a ROM bank; a table carries one bank,
 * so entries of two banks interleave by frames.
 *
 * ## Orders to the driver
 *
 * apuStreamOrder(b0, b1, b2) queues three bytes for the sound driver, from
 * any RAM (the arguments are values: compute them as you like). The next
 * apuStreamVblank() writes the oldest one to the ports, in the vblank, where
 * HDMA writes nothing, ahead of the stream: it waits neither for the queued
 * entries nor for their tick guard. The receiver takes it once and hands it
 * to the driver at the point marked DRIVER ORDER; its acknowledge comes back
 * in bit 6 of $2143, and each vblank until it does, the same order is
 * written again, which the receiver ignores if it took it in the meantime:
 * executed once, never lost, even if a frame is late or replays its table.
 * The queue holds APUSTREAM_ORDERS_MAX orders.
 *
 * When it arrives: the order is on the ports from the vblank part to line 0
 * (some 30 lines in NTSC, 80 in PAL). A receiver deaf in its tick over all
 * of that window misses it; the next vblank writes it again and leaves that
 * frame's HDMA empty (no rows: the stream loses the frame), so the order
 * stays on the ports until the receiver hears it. At the end of the vblank
 * part, if the receiver has taken the order already, the next one goes out
 * too: two a vblank at most. Measured on luna (devtools/apustreambench,
 * `order` grid: four tick phases, a stream kept running), in frames from
 * the request to the vblank the receiver took it in, 1 being the next one:
 *
 * | Load | Tick work | NTSC | PAL |
 * |---|---|---|---|
 * | an order every frame | 2 860 cycles | 1 (87 to 92 %), 2 | 1 |
 * | an order every frame | 7 000 cycles | 1 (67 %), 2 | queue full: up to 15 and more |
 * | three every 30 frames | 2 860 cycles | 1 to 3 | 1 to 3 |
 * | three every 30 frames | 7 000 cycles | 1 to 4 | 1 to 6 |
 *
 * No order was lost nor taken twice in any run, nor in the fixture
 * testing/fixtures/stress/apu_order (where a burst after a missed vblank
 * waits 4 frames). The PAL row with 7 000 cycles: the 50 Hz tick drifts
 * half a line a frame against the picture, so a receiver deaf at the end
 * of the vblank part stays so for hundreds of frames: one order a frame at
 * most, and a vblank it misses is never caught up. At one order a frame, an
 * empty frame was left for 4 to 7 % of the orders (2 860) and 17 % (7 000)
 * in NTSC, none and 7 % in PAL. A request made after
 * apuStreamVblank() in a frame goes out in the next vblank.
 *
 * ## The receiver
 *
 * apuStreamLoadReceiver() uploads the stock receiver (lib/source/
 * apustream_recv.spc700.asm) to APU RAM $0200. A sound driver that streams
 * its samples embeds that receiver instead and does its own work at the
 * point marked DRIVER TICK; the stock one stands in for it with a timer at
 * 50 Hz and ApuStreamConfig.tickWork busy iterations a tick; at DRIVER
 * ORDER it adds b2 to the byte at APU RAM b0 | b1 << 8 (a stand-in for the
 * tests, which can write anywhere: send it only addresses meant for it).
 * While the
 * receiver is in its tick it does not see the rows: the rest of that frame's
 * rows are lost (they come again next frame), which is why the throughput
 * depends on where the tick falls in the frame.
 *
 * ## Its RAM
 *
 * The module keeps its HDMA tables, its queue and its state, about 6 KB, in
 * one WRAM bank, none in the C band below $2000: $7E above $2000 by default,
 * or $7F with `APUSTREAM_BANK := 7F` in the project's Makefile (the library
 * ships the module assembled for each bank; the link takes the one named).
 * In $7F it is placed like a project's own $7F buffers (`.RAMSECTION ...
 * BANK $7F SLOT 3`) and the linker keeps the two apart. The calls and their
 * costs do not change with the bank.
 *
 * @warning While the stream runs, the APU ports $2140-$2143 belong to it:
 *   no apuUpload(), no other driver command. HDMA channels 0 and 7 are
 *   refused (the NMI's DMA uses them). APU RAM $0000-$02FF must not be a
 *   destination: the receiver's direct page ($0002-$0016), the SPC700's
 *   registers ($00F0-$00FF: a byte stored there sets a timer, the DSP
 *   address, the ports...), the stack page and the receiver's resident
 *   code ($0200-$02FF). Its start-up code is uploaded at $0300 (83 bytes)
 *   and runs once, before the stream: destinations may cover it, but
 *   apuStreamLoadReceiver() overwrites whatever was there. Neither this
 *   module nor the receiver checks it; opensnes-apustream refuses such an
 *   --aram. apuStreamInit() and
 *   apuStreamStop() write hdma_enabled_state: call them from the main
 *   thread, never from an nmiSet() callback (as hdmaEnableMask()).
 *   Tested on luna only, not on a console.
 *
 * @author OpenSNES Team
 * @copyright MIT License
 */

#ifndef OPENSNES_APUSTREAM_H
#define OPENSNES_APUSTREAM_H

#include <snes/types.h>

/** @brief APU RAM address the stock receiver is uploaded to and run from */
#define APUSTREAM_RECEIVER_ADDR 0x0200

/** @brief Entries the queue holds (pushed and not yet done) */
#define APUSTREAM_QUEUE_MAX 64

/** @brief Most rows of one entry (3 bytes a row) */
#define APUSTREAM_ROWS_MAX 63

/** @brief Orders the queue holds (apuStreamOrder), the one being sent included */
#define APUSTREAM_ORDERS_MAX 8

/**
 * @brief One entry of a stream, as opensnes-apustream writes it in ROM
 *
 * Six bytes, in this order (the assembly reads them by offset).
 */
typedef struct ApuStreamEntry {
    u16 header;   /**< address of the header record (D lo, D hi, 2m, 0) in `bank` */
    u16 data;     /**< address of the 3m data bytes in `bank` */
    u8  bank;     /**< ROM bank of the header and the data */
    u8  rows;     /**< m, 1 to 63 */
} ApuStreamEntry;

/**
 * @brief The three HDMA channels and the stock receiver's simulated work
 *
 * HDMA serves channels in increasing order on each line; the number must be
 * written last, so `channelNumber` is above the two others. 1, 2, 3 is the
 * usual choice. Channels 0 and 7 are refused.
 */
typedef struct ApuStreamConfig {
    u8  channelPairs;    /**< mode 1 to $2140-41 (default 1) */
    u8  channelSingles;  /**< mode 0 to $2142 (default 2) */
    u8  channelNumber;   /**< mode 0 to $2143, highest of the three (default 3) */
    u8  reserved;        /**< 0 */
    u16 tickWork;        /**< stock receiver: busy iterations per 50 Hz tick (10 SPC700 cycles each), 0 = none */
} ApuStreamConfig;

/** @brief Counters for diagnostics (apuStreamGetStats) */
typedef struct ApuStreamStats {
    u16 commits;   /**< tables committed (one a frame when on time) */
    u16 bad;       /**< acknowledges refused (not a code of the window): table kept */
    u16 aborts;    /**< commits refused because V had left the vblank: table kept */
    u16 empty;     /**< empty tables committed while entries were queued (guarded or in another bank) */
} ApuStreamStats;

/**
 * @brief Upload the stock receiver to APU RAM $0200 and start it
 *
 * Waits for the IPL ROM (apuWaitBoot), uploads, executes. Call once after
 * reset, instead of loading another APU program.
 *
 * @return 0; 1 the IPL did not answer (apuWaitBoot()); 2 a byte of the
 *         upload was not acknowledged (apuUpload()); 4 the IPL did not
 *         acknowledge the jump (apuExecute()). Not 0: do not call
 *         apuStreamInit().
 */
u16 apuStreamLoadReceiver(void);

/**
 * @brief Handshake with the receiver, set up the channels, build the first table
 *
 * From the main thread. On success it points the three channels at an
 * empty table and switches them on (HDMAEN and hdma_enabled_state, as
 * hdmaEnableMask() does); the first apuStreamVblank() points them at the
 * stream. The vblank part never writes HDMAEN.
 *
 * @param config the channels and the stock receiver's tick work
 * @return 0; 1 channels refused; 2, 4 or 8 the receiver did not answer
 *         (step 1, 2 or 3 of the handshake)
 */
u16 apuStreamInit(const ApuStreamConfig *config);

/**
 * @brief Queue an entry
 *
 * @param entry the entry in ROM (it is copied: the table may be anywhere)
 * @param tick  send it only once the receiver's tick count has reached this
 *              value (0 at the start: no wait)
 * @return a ticket for apuStreamDone() (never 0), or 0 when the queue is
 *         full or the entry has 0 or more than 63 rows
 */
u16 apuStreamPush(const ApuStreamEntry *entry, u16 tick);

/**
 * @brief Queue an order of three bytes for the driver
 *
 * Sent by apuStreamVblank(), oldest first, one a vblank, ahead of the
 * stream; taken once by the receiver, which hands b0, b1, b2 to the driver
 * at DRIVER ORDER (lib/source/apustream_recv.spc700.asm). An order of two
 * bytes passes anything as b2. From the main thread; IRQs are masked for a
 * few instructions.
 *
 * @return 1; 0 when the queue is full (APUSTREAM_ORDERS_MAX) or the stream
 *         is not running (before apuStreamInit(), after apuStreamStop())
 */
u16 apuStreamOrder(u8 b0, u8 b1, u8 b2);

/** @brief Orders queued and not yet taken by the receiver (0: all delivered) */
u16 apuStreamOrders(void);

/**
 * @brief The vblank part: commit the table of the acknowledged position
 *
 * In the vblank, every frame: from an nmiSet() callback or right after
 * WaitForVBlank(). Reads $2140/$2143, the V counter (through $2137) and
 * writes $43x2 and $43x7 of the channels, IRQs masked from the V read to
 * the last write. With an order queued, it first writes $2140-$2143 (the
 * order), after a V read of its own. Commits nothing (counted as an abort) when V has left the
 * vblank or the acknowledged slot is outside its table. 3 to 8 lines (it
 * ends by line 238 in NTSC; 240 with an order a frame, up to 850 dots
 * more).
 */
void apuStreamVblank(void);

/**
 * @brief The picture part: mark the entries done and build the next tables
 *
 * During the picture, after apuStreamVblank(), every frame. Does nothing if
 * no table was committed since its last run.
 */
void apuStreamUpdate(void);

/**
 * @brief Whether the entry of a ticket is stored in APU RAM
 *
 * A ticket names its queue place: it stays valid for the next 1 023 pushes
 * (APUSTREAM_QUEUE_MAX places, 65 536 / 64 tickets), plenty for an entry
 * waited on; an older one may answer for a later entry of the same place.
 *
 * @return 1 done, 0 not yet
 */
u16 apuStreamDone(u16 ticket);

/** @brief Entries pushed and not yet done */
u16 apuStreamPending(void);

/** @brief Free places in the queue (APUSTREAM_QUEUE_MAX - entries held) */
u16 apuStreamFree(void);

/** @brief The receiver's tick count, as read by the last apuStreamUpdate() */
u16 apuStreamTicks(void);

/** @brief Bytes of the entries done since apuStreamInit() */
u32 apuStreamBytes(void);

/** @brief Copy the diagnostic counters */
void apuStreamGetStats(ApuStreamStats *out);

/**
 * @brief Switch the three channels off; the stream ends
 *
 * From the main thread, never from an nmiSet() callback: it clears its
 * bits of hdma_enabled_state as hdmaDisableMask() does, and an NMI doing
 * that between such a read and its write would be undone. Best right after
 * WaitForVBlank(), between two frames. The receiver keeps running and
 * listening (its tick goes on, whatever the ports last held): write
 * nothing to the ports it could take for a row or an order ($C0, $C1 on
 * $2143) before replacing it; an order already on the ports may still be
 * taken.
 * Orders still queued are not sent. Restarting needs a new receiver (apuStreamLoadReceiver() after apuReset()
 * by a driver that supports it, or a reset).
 */
void apuStreamStop(void);

#endif /* OPENSNES_APUSTREAM_H */
