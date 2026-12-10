/**
 * @file main.c
 * @brief 16 KB sent to APU RAM during the picture, by HDMA, with the apustream module
 * @ingroup examples
 *
 * The usual way to move data to the SPC700 is the CPU writing the four
 * APU ports in a loop: every byte costs CPU time, and a game streaming
 * samples during play pays it every frame. The apustream module hands the
 * job to HDMA instead: three channels write one "row" of three bytes to
 * the ports on every line of the picture, and a small receiver on the
 * SPC700 stores the rows it is waiting for and acknowledges them. The CPU
 * spends about three lines of the vblank rereading that acknowledge and
 * repointing the channels, and a share of the frame rebuilding the next
 * table; the bytes themselves go by on their own.
 *
 * The data is res/payload.bin, 16 000 bytes, cut by opensnes-apustream
 * (its settings in res/payload.bin.toml: to APU RAM $2000) into entries of
 * up to 189 bytes. The program pushes them as the queue has room, and
 * prints how many bytes the receiver has acknowledged.
 *
 * ROM mode: LoROM (project default).
 *
 * @par SNES Concepts
 * - HDMA indirect mode to the APU ports $2140-$2143 (three channels: a
 *   pair, a single, the row number)
 * - A receiver on the SPC700 that acknowledges what it stored, so that a
 *   frame where the CPU is late replays rows instead of losing them
 * - The vblank part (short, reads the acknowledge, repoints $43x2) and the
 *   active part (builds the next table) of a per-frame engine
 * - Converting a file at build time by its settings file
 *   (opensnes-apustream)
 *
 * @par What to Observe
 * The byte count climbs from 0 to 16000 in about a second and DONE
 * appears with the number of frames it took and the tables committed (one
 * a frame); QUEUED counts the entries not yet stored; TICKS is the
 * receiver's 50 Hz count, which stops with the
 * stream (apuStreamStop() switches the channels off; the receiver keeps
 * counting, but nothing reads its ports any more). The tests read APU RAM: the
 * 16 000 bytes at $2000 are the file's, and the byte after them is
 * untouched, in NTSC and in PAL.
 *
 * @par Modules Used
 * console, dma, text, background, sprite, apustream
 *
 * @see lib/include/snes/apustream.h, docs/tools/opensnes-apustream.md
 */

#include <snes.h>
#include <snes/apustream.h>
#include "res/payload.inc"

/** @brief The channels: pairs, singles, row number (the number on the highest); no tick work */
static const ApuStreamConfig cfg = { 1, 2, 3, 0, 0 };

/** @brief Entries pushed so far */
u16 pushed;
/** @brief apuStreamLoadReceiver() then apuStreamInit() result: 0 when both worked */
u16 stream_error;
/** @brief Frames from the first push to the last entry acknowledged (0 while streaming) */
u16 stream_frames;
/** @brief Frames since the first push */
u16 frames;
/** @brief The ticket of the last entry, for apuStreamDone() */
u16 last_ticket;
/** @brief 1 once apuStreamStop() has switched the channels off */
u16 stopped;
/** @brief The module's counters at the end: tables committed, refused acknowledges... */
ApuStreamStats stats;

/** @brief Push entries while the queue has room */
static void refill(void) {
    u16 ticket;

    while (pushed < payload_ENTRIES && apuStreamFree()) {
        ticket = apuStreamPush(&payload_entries[pushed], 0);
        pushed++;
        if (pushed == payload_ENTRIES)
            last_ticket = ticket;
    }
}

/**
 * @brief Entry point: load the receiver, start the stream, print its progress
 *
 * The loop is the two-part pattern of the module: apuStreamVblank() right
 * after WaitForVBlank() (it must finish inside the vblank), then
 * apuStreamUpdate() and the rest of the frame's work.
 *
 * @return Never returns.
 */
int main(void) {
    u16 bytes;

    textModeInit();
    setColor(0, RGB(2, 2, 6));

    textPrintAt(2, 2, "APU STREAM - HDMA TO APU RAM");
    textPrintAt(2, 5, "TO  $2000");
    textPrintAt(2, 7, "BYTES");
    textPrintAt(14, 7, "/ 16000");

    stream_error = apuStreamLoadReceiver();
    if (!stream_error)
        stream_error = apuStreamInit(&cfg);
    if (stream_error) {
        textPrintAt(2, 10, "RECEIVER ERROR");
    } else {
        refill();
    }

    WaitForVBlank();
    setScreenOn();

    while (1) {
        WaitForVBlank();
        if (stream_error || stopped)
            continue;
        if (stream_frames) {
            /* the stream is over: the channels off, in the vblank, and the
             * ports free for whatever talks to the SPC700 next */
            apuStreamStop();
            stopped = 1;
            continue;
        }
        apuStreamVblank();
        apuStreamUpdate();
        refill();
        frames++;
        /* the entries of one ROM bank finish in push order: the last
         * ticket done means every entry is */
        if (pushed == payload_ENTRIES && apuStreamDone(last_ticket)) {
            stream_frames = frames;
            textPrintAt(2, 10, "DONE IN");
            textSetPos(10, 10);
            textPrintU16(stream_frames);
            textPrint(" FRAMES");
            apuStreamGetStats(&stats);
            textPrintAt(2, 12, "TABLES");
            textSetPos(10, 12);
            textPrintU16(stats.commits);
        }
        /* the receiver's 50 Hz tick count: what apuStreamPush()'s guard
         * compares with */
        textPrintAt(2, 8, "TICKS");
        textSetPos(8, 8);
        textPrintU16(apuStreamTicks());
        /* entries pushed and not yet stored: the queue drains to 0 */
        textPrintAt(16, 8, "QUEUED");
        textSetPos(23, 8);
        textPrintU16(apuStreamPending());
        textPrint(" ");
        /* apuStreamBytes() counts 3 bytes a row of every entry done: the
         * last entry of the file starts 2 bytes early (it rewrites the end
         * of the one before rather than write past the file), so the count
         * ends at 16002 */
        bytes = (u16)apuStreamBytes();
        if (bytes > payload_BYTES)
            bytes = payload_BYTES;
        textSetPos(8, 7);
        textPrintU16(bytes);
    }

    return 0;
}
